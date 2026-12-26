#include "octet/core/SessionController.h"
#include "composition.h"
#include "controller_explanation.h"
#include "controller_requests.h"
#include "controller_versions.h"
#include "controller_worker.h"
#include "edit_history.h"
#include "octet/core/ExplanationPrompt.h"
#include "octet/core/GenerationPrompt.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>

namespace octet {
namespace {

using Param = SessionController::Param;

constexpr std::size_t kExampleTracks = 4;
// The host keeps parameter values as float. A value that comes back from the host with only this rounding
// error is not a change.
constexpr double kHostRounding = 1e-6;
// Processor time divided by audio time. All tracks play on one thread, so 1.0 is the end for one part and for
// the sum. The host and other plugins need time also, so the user gets a message before.
constexpr double kMaxPartLoad = 1.0;
// If the computer is busy, for example with 16 loads at the same time, the average and the peak become higher
// together. Only a peak that is much higher than the average comes from the part.
constexpr double kPeakOfAverage = 4.0;
constexpr double kHighSessionLoad = 0.6;
// update() comes about each 33 ms. A repaired part takes over in this time before the track starts again, so
// that its first note is complete. The old part loses only this end of its last notes.
constexpr double kSecondsBeforeLoop = 0.1;
constexpr std::int64_t kMeasureDelay = 2'000'000'000; // nanoseconds after the last edit
constexpr std::string_view kNoSound = "The track still has no sound.";
constexpr std::string_view kNoProvider = "GrooveLM is not connected to a model. Open the model settings.";
constexpr double kMaxLoopsToWait = 2.0; // for example if the interface was busy at each loop start

Param knobParam(int knob) {
    return static_cast<Param>(static_cast<int>(Param::knob1) + knob);
}

/// The host has 16 parameters for the knobs of each track, but an old sound has only 4 knobs (F7).
bool hasKnob(const Part& part, int knob) {
    return knob >= 0 && static_cast<std::size_t>(knob) < part.knobs.size();
}

/// True if a step has a value for a place without a knob.
bool hasValueWithoutKnob(const std::vector<StepSettings>& list, const KnobList& knobs) {
    const auto first = static_cast<std::ptrdiff_t>(knobs.size());
    return std::any_of(list.begin(), list.end(), [first](const StepSettings& settings) {
        return std::any_of(settings.values.begin() + first, settings.values.end(),
                           [](const auto& value) { return value.has_value(); });
    });
}

/// Returns true if the value changed.
template <typename T> bool assign(T& target, T value) {
    if (target == value)
        return false;
    target = std::move(value);
    return true;
}

/// Ignores a value that is not a number, and a change that is only a rounding error.
bool assignPosition(double& target, double value, double low, double high) {
    if (!std::isfinite(value))
        return false;
    value = std::clamp(value, low, high);
    return std::abs(value - target) > kHostRounding && assign(target, value);
}

std::string asSentence(std::string text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
        text.pop_back();
    if (text.empty())
        return "The backend gave no reason.";
    if (text.back() != '.' && text.back() != '!' && text.back() != '?')
        text += '.';
    return text;
}

std::int64_t steadyNanoseconds() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

bool isBlank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

std::string percent(double part) {
    return std::to_string(std::lround(std::min(part, 1000.0) * 100.0)) + " percent";
}

void append(std::string& text, const std::string& sentence) {
    if (!text.empty() && !sentence.empty())
        text += ' ';
    text += sentence;
}

std::string versionName(const TrackVersion& version) {
    return "Version " + std::to_string(version.number);
}

/// The places of the knobs with this effect in the check.
std::vector<std::size_t> knobsWith(KnobEffect effect, const Part& part, const CheckResult& check) {
    std::vector<std::size_t> knobs;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if (check.knobEffects[i] == effect)
            knobs.push_back(i);
    return knobs;
}

/// For the user: one sentence for all knobs. A sound without knob pages has one sentence for each knob (F7).
std::string describeKnobs(const Part& part, const std::vector<std::size_t>& knobs, const std::string& one,
                          const std::string& many) {
    const auto nameOf = [&](std::size_t knob) {
        return displayPlace(knob, part.knobs.hasPages()) + " (" + part.knobs[knob].label + ")";
    };
    std::string text;
    if (!part.knobs.hasPages() || knobs.size() == 1) {
        for (const std::size_t knob : knobs)
            append(text, nameOf(knob) + " " + one);
        return text;
    }
    for (const std::size_t knob : knobs)
        text += (text.empty() ? many + ": " : ", ") + nameOf(knob);
    return text.empty() ? text : text + ".";
}

/// K7: a knob that does nothing does not stop the part, but the user must know it.
std::string describeKnobEffects(const Part& part, const CheckResult& check) {
    std::string text =
        describeKnobs(part, knobsWith(KnobEffect::silent, part, check), "does not change the sound.",
                      "These knobs do not change the sound");
    append(text, describeKnobs(part, knobsWith(KnobEffect::hiddenByLock, part, check),
                               "has no effect now, because of a locked knob.",
                               "These knobs have no effect now, because of a locked knob"));
    return text;
}

/// The same for the model, with the variable of each knob. A knob that only a locked knob hides is not in it,
/// because the model cannot change the locked knob.
std::string describeSilentKnobsForModel(const Part& part, const std::vector<std::size_t>& knobs) {
    std::string text;
    for (const std::size_t knob : knobs)
        append(text, displayPlace(knob, part.knobs.hasPages()) + " (kK" + std::to_string(knob + 1) + ", \"" +
                         part.knobs[knob].label + "\") does not change the sound.");
    return text;
}

/// F2: the user must know that the model did not see the notes of these tracks.
std::string describeMissingHarmony(const std::vector<int>& trackNumbers) {
    if (trackNumbers.empty())
        return {};
    std::string list = std::to_string(trackNumbers.front());
    for (std::size_t i = 1; i < trackNumbers.size(); ++i)
        list += (i + 1 < trackNumbers.size() ? ", " : " and ") + std::to_string(trackNumbers[i]);
    return (trackNumbers.size() == 1 ? "The notes of track " : "The notes of the tracks ") + list +
           " did not go to the model, because the other tracks have too many notes.";
}

/// F4: the mutes and the step settings belong to the notes, so they do not fit new notes.
std::string describeLostSteps(const TrackVersion& source) {
    if (source.part.mutedSteps.empty() && source.part.stepSettings.empty())
        return {};
    return "The model wrote new notes. The muted steps and the step settings of version " +
           std::to_string(source.number) + " are not in this version.";
}

/// F7: the places of the knobs have different meanings in the two sounds, so the new version cannot take the
/// locks and the step values of the source.
struct KnobLosses {
    int source = 0; // the number of the version
    bool locks = false;
    bool stepValues = false;
    bool automation = false; // the host moved the knobs of a sound without knob pages
};

std::string describeKnobLosses(const Part& part, const KnobLosses& losses) {
    if (!losses.locks && !losses.stepValues && !losses.automation)
        return {};
    const std::string rest = " of version " + std::to_string(losses.source) + " are not in it.";
    std::string text = "This version has " + std::to_string(part.knobs.size()) + " knobs.";
    if (losses.locks)
        append(text, "The locks" + rest);
    if (losses.stepValues)
        append(text, "The knob values of the steps" + rest);
    if (losses.automation)
        append(text, "Automation of the knobs 1 to 4 now moves the Texture knobs.");
    return text;
}

bool hasLocks(const Part& part) {
    return std::any_of(part.knobs.begin(), part.knobs.end(), [](const Knob& knob) { return knob.locked; });
}

bool hasStepValues(const Part& part) {
    return std::any_of(part.stepSettings.begin(), part.stepSettings.end(), [](const StepSettings& settings) {
        return std::any_of(settings.values.begin(), settings.values.end(),
                           [](const auto& value) { return value.has_value(); });
    });
}

/// F4: the answer has "none" for a unit that the model cannot write. The knob keeps the unit of the source,
/// so that its step values also stay.
void restoreUnits(Part& part, const Part& source) {
    if (part.knobs.size() != source.knobs.size())
        return;
    for (std::size_t i = 0; i < part.knobs.size(); ++i) {
        const Knob& old = source.knobs[i];
        Knob restored = part.knobs[i];
        restored.unit = old.unit;
        if (part.knobs[i].unit.empty() && !isUnitOfAnswer(old.unit) && restored.hasSameMeaning(old))
            part.knobs[i] = std::move(restored);
    }
}

std::string describeRemovedNotes(const PartImportResult& parsed, int bars) {
    if (parsed.removedNotes == 0)
        return {};
    return std::to_string(parsed.removedNotes) + " of the notes start after bar " +
           std::to_string(parsed.lastBar) +
           (parsed.lastBar > bars ? ". GrooveLM cannot store later notes."
                                  : ", which is the last bar of the part.") +
           " The part does not have these notes.";
}

/// The session codec already repairs files. This protects the engine from a session that code made.
void repair(Session& session) {
    auto& tracks = session.tracks;
    if (tracks.size() > static_cast<std::size_t>(kMaxTracks))
        tracks.resize(static_cast<std::size_t>(kMaxTracks));
    for (const Track& track : tracks)
        session.nextTrackId = std::max(session.nextTrackId, track.id + 1);
    for (auto track = tracks.begin(); track != tracks.end(); ++track) {
        const auto isEarlier = [&](auto matches) { return std::any_of(tracks.begin(), track, matches); };
        if (track->id == 0 || isEarlier([&](const Track& t) { return t.id == track->id; }))
            track->id = session.nextTrackId++;
        if (track->slot < 0 || track->slot >= kMaxTracks ||
            isEarlier([&](const Track& t) { return t.slot == track->slot; }))
            track->slot = session.freeSlot();
        if (track->current() == nullptr)
            track->currentVersion = -1;
    }
}

/// The processor load of a version, from its check or from a load. The file does not have it, because the
/// file can come from a different person or a different computer.
struct KnownLoad {
    double sampleRate = 0.0;
    double load = 0.0;  // processor time divided by audio time
    bool isOld = false; // the user changed the notes or the steps after the measurement
};

/// True if the part has short moments with too much work. See kPeakOfAverage.
bool hasHighPeak(const LoadResult& load) {
    return load.peakLoad > std::max(kMaxPartLoad, kPeakOfAverage * load.cpuLoad);
}

/// The version that plays while the model repairs its knobs (K7).
struct FirstVersion {
    int number = 0;
    int source = 0; // the version that gave its locks, or 0. The message can name it (F7)
    std::ptrdiff_t silentKnobs = 0;
    std::string note;        // for the user
    std::uint64_t edits = 0; // TrackState::edits when it started
};

/// The model changes the version that also gives the locked knobs (F4). The values are those of the start of
/// the writing step.
struct Adaptation {
    bool keepsComposition = false; // the checkbox at the click
    std::string adaptedFrom;       // of the new version
    std::vector<Note> sentNotes;   // of the request
    int steps = kMaxSteps;         // the length for new notes
    int bars = kBarChoices.back();
};

/// The audio clip at the click (F5).
struct GenerationAudio {
    ClipMeasurements values;
    AudioMode mode = AudioMode::match;
    std::shared_ptr<const AudioClip> clip; // null: the model gets only the values
};

/// What a change needs if a model writes it.
struct Generation {
    std::shared_ptr<ModelProvider> provider;
    std::string model;     // of the request
    std::int64_t deadline; // G10, of the clock
    std::string userPrompt;
    std::string prompt;        // without names (G2)
    std::string promptNote;    // for the user: names were replaced
    std::string harmonyNote;   // for the user: the notes of some tracks did not fit in the request (F2)
    std::string lostStepsNote; // for the user: the new notes have no mutes and no step settings (F4)
    std::string knobCountNote; // for the user: the source has a different number of knobs (F7)
    std::string request;       // of step 2, without the locked knobs
    int bars = 4; // of the request, because the user can change the session during the generation
    Scale scale;
    std::string answer;
    bool isRepair = false;             // the model already got the reason of a failure (G6)
    std::string repairReason;          // the same reason, for the model
    std::ptrdiff_t silentKnobs = 0;    // of the part that loads; more than 0: it needs a repair after that
    std::string knobProblem;           // the same knobs, for the model
    std::optional<FirstVersion> first; // only during the repair of a version that already plays
    std::optional<Adaptation> adaptation; // empty: the model writes a new sound
    std::optional<GenerationAudio> audio; // F5
    std::string audioNote;                // for the user: the model did not get the audio (F5)
};

AudioTask audioTask(const Generation& generation) {
    if (!generation.adaptation)
        return AudioTask::newPart;
    return generation.adaptation->keepsComposition ? AudioTask::adaptSoundOnly : AudioTask::adapt;
}

/// A version on its way to become the current one. The session does not change before the instrument is
/// loaded.
struct Change {
    enum class Stage {
        read,  // request to a model
        write, // request to a model
        check,
        load,
        wait // for the start of the track
    };

    Stage stage = Stage::load;
    std::uint64_t generation = 0; // of its job or request
    std::optional<Generation> model;
    TrackVersion version;
    bool isNew = false;                         // false: a version from the list
    std::optional<std::string> newPrompt;       // goes to the track together with the version
    bool keepsLocks = false;                    // K4 is for new parts, not for examples and old versions
    int lockVersion = 0;                        // the number of the version that gives the locked knobs, or 0
    std::array<bool, kKnobCount> lockedKnobs{}; // they came from that version (K4)
    bool keepsNotes = false;                    // the composition also comes from that version (F4)
    std::optional<Preset> preset;               // F3
    int sourceVersion = 0; // F3: the number of the version that gives the other half of `preset`, or 0
    std::optional<KnownLoad> load;
    std::string importNote;             // for the user, after the change: from the text of the part
    std::string knobCountNote;          // the same as in Generation, for a change without a model
    std::string checkNote;              // the same, from the check
    std::unique_ptr<Instrument> loaded; // in the stage `wait`
    std::int64_t waitsUntil = 0;        // the same, of the clock
};

/// Adds the numbers of the versions that this change needs.
void addVersionsOf(const Change& change, std::vector<int>& numbers) {
    if (change.keepsLocks)
        numbers.push_back(change.lockVersion);
    if (change.sourceVersion != 0)
        numbers.push_back(change.sourceVersion);
    if (change.model && change.model->first)
        numbers.push_back(change.model->first->source);
    if (!change.isNew && !change.model) // the user selected it
        numbers.push_back(change.version.number);
}

/// Everything about a track that is not in the session file.
struct TrackState {
    std::shared_ptr<Instrument> instrument; // what plays; null: no sound
    bool stopped = false;     // the instrument gives silence: a runtime error or the overload protection
    std::uint64_t reload = 0; // generation of the job that loads the current version, or 0
    /// The two changes are independent: the user can listen to other versions while the model works (G9).
    std::optional<Change> change;      // by the user: a part, an example or a version from the list
    std::optional<Change> modelChange; // a generation
    std::uint64_t edits = 0;           // knobs, notes and steps that the user changed
    std::string soundProblem;          // why the current version has no sound, or empty
    std::string message;               // about the last change; more important than soundProblem
    bool failed = false;               // is `message` about a failure?
    std::map<int, KnownLoad> loads;    // by version number
    // After an edit, the current version plays on without a check. A job then measures its load.
    std::optional<std::int64_t> measuresAt; // the time of the clock to start the job
    std::uint64_t measurement = 0;          // generation of the job, or 0
    std::string loadProblem;                // from the job, or empty
    /// The problem for each sample rate at which the current version did not load. The same load gives the
    /// same error, and it can cost memory each time. Only the user starts it again.
    std::map<double, std::string> failedLoads;
    std::string cleanPrompt; // the model already looked for names in this text (G2)
    std::optional<TrackAudio> audio; // F5
};

} // namespace

std::string_view name(TrackPhase phase) {
    switch (phase) {
    case TrackPhase::empty:
        return "empty";
    case TrackPhase::ready:
        return "ready";
    case TrackPhase::loading:
        return "loading";
    case TrackPhase::reading:
        return "reading the prompt";
    case TrackPhase::writing:
        return "writing";
    case TrackPhase::checking:
        return "checking";
    case TrackPhase::repairing:
        return "repairing";
    case TrackPhase::needsGeneration:
        return "needs generation";
    case TrackPhase::unavailable:
        return "unavailable";
    }
    return "empty";
}

struct SessionController::Impl {
    struct Removed {
        Track track;
        std::size_t index = 0;
        std::string backendId; // of the session at that time
        TrackState state;
    };
    using History = EditHistory<Removed>;

    Impl(SessionController& controller, BackendRegistry& backends, Engine& audioEngine, Engine::Clock source)
        : owner(controller), registry(backends), engine(audioEngine),
          clock(source != nullptr ? source : steadyNanoseconds) {
        session = makeNewSession(usableBackendId());
        findBackend();
        states[session.tracks.front().id];
    }

    // --- backend ---
    std::string usableBackendId() const;
    void findBackend();
    bool canPlay(const Track&) const;
    void changeBackend(const std::string& id);

    // --- session ---
    void touch() { ++revision; }
    void open(Session);
    void close(Track&);
    void openTrack(Track&);
    void clearMix(int slot, bool wasSolo);
    Session makeExampleSession() const;
    std::uint64_t addTrack(Track, std::size_t index);
    Removed takeOut(std::size_t index);
    std::uint64_t putBack(Removed);
    std::size_t indexOf(std::uint64_t id) const;

    // --- history ---
    void remember(OtherPattern before, PatternData& after, std::uint64_t gesture);
    void changePattern(Track&, PatternData);
    void changeBars(int bars);
    bool isUsable(const History::Entry&) const;
    std::pair<History::Entry, std::optional<std::uint64_t>> use(History::Entry);

    // --- slots of the engine ---
    void report(int slot, Param param, double value) const {
        if (owner.onParameterChanged)
            owner.onParameterChanged(slot, param, static_cast<float>(value));
    }
    void sendMix(const Track&);
    void sendKnobs(const Track&);
    Engine::Program makeProgram(const Track&, const TrackState&) const;
    void sendPattern(const Track&);
    void sendAllPatterns();
    void countEdit(Track&, bool changesSound = true);

    // --- jobs ---
    Job makeJob(Job::Kind, const Track&, const Part&);
    std::uint64_t submit(Job job) {
        const auto generation = job.generation;
        worker.submit(std::move(job));
        return generation;
    }
    void stopReload(TrackState&);
    void stop(std::optional<Change>&);
    void stopChanges(TrackState&);
    void startReload(const Track&);
    Job makeReload(const Track&);
    void stopMeasurement(TrackState&);
    void startMeasurements();
    void finishMeasurement(const Track&, const JobResult&);
    static std::string describeLoadAfterEdit(const LoadResult&);
    bool tellLoadProblem(const Track&, std::string problem);
    bool wasEdited(const Track&, const JobResult&) const;
    Job makeChangeLoad(const Track&, const Change&);
    bool mustMeasure(const std::optional<KnownLoad>&) const;
    std::optional<KnownLoad> knownLoad(const Track&, int versionNumber) const;
    static std::optional<Change>& place(TrackState&, const Change&);
    void startChange(const Track&, Change);
    void applyResults();
    void apply(JobResult);
    void finishReload(const Track&, JobResult);
    std::vector<int> versionsInUse(const Track&) const;
    int addNewVersion(Track&, Change&) const;
    static const TrackVersion* lockSource(const Track&, const Change&);
    static const TrackVersion* fittingLockSource(const Track&, const Change&);
    static bool addNewLocks(const Track&, Change&);
    static bool joinAgain(const TrackVersion& source, const Scale& sessionScale, Change&);
    void copyEdits(const Track&, Change&) const;
    static void noteLostSteps(const Track&, Change&);
    static KnobLosses knobLosses(const Track&, const Change&);
    void noteKnobCount(const Track&, Change&) const;
    Part partForCheck(const Change&) const;
    void finishCheck(Track&, Change, const JobResult&);
    void finishChange(Track&, Change, JobResult);
    void switchVersion(Track&, Change, std::unique_ptr<Instrument>);
    void findStoppedInstruments();
    std::string describeHighLoad() const;

    // --- generation ---
    std::int64_t requestDeadline() const { // G10
        return clock() + static_cast<std::int64_t>(kGenerationTimeoutSeconds * 1e9);
    }
    bool needsNameCheck(const Track&) const;
    void sendRequest(const Track&, Change&);
    static std::string partRequest(const Track&, const Change&);
    void startWriting(const Track&, Change);
    void applyAnswer(RequestResult);
    void finishReading(Track&, Change, const ModelAnswer&);
    void finishWriting(const Track&, Change, ModelAnswer);
    void describeSource(const TrackVersion& source, Generation&) const;
    std::string reasonNotToGenerate(const Track&) const;
    TrackAudio* findAudio(std::uint64_t trackId);
    static PartImportOptions answerFormat(const Generation&);
    bool readPart(const Track&, Change&, const std::string& json, const PartImportOptions&,
                  std::string& error) const;
    static std::string useNotes(Change&, const TrackVersion& source, const PartImportResult&);
    void repairOrFail(const Track&, Change, const std::string& error, const std::string& message);
    void startKnobRepair(const Track&, Generation, int source);
    bool canReplaceFirst(const Track&, const Change&) const;
    void addToList(Track&, Change);
    void playRepairedParts();
    double loopBeats(const Track&) const;
    bool isLoopStartNear(const Track&) const;
    void fail(const Track&, const Change&, const std::string& message);
    void endRepair(const Track&, const Generation&, const std::string& result);
    std::string workNote(const Track&) const;
    std::string repairNote(const Track&) const;
    void forgetRepairNote(const Track&);
    void stopModelWork();
    void stopLateRequests();

    // --- status ---
    TrackStatus status(const Track&) const;
    TrackStatus workStatus(const Track&) const;
    TrackPhase phase(const Track&, const TrackState&) const;
    std::string whatContinues(const Track&) const;
    void correctNoSoundMessage(const Track&);
    void tell(const Track&, std::string message, bool failed);
    void tellSoundProblem(const Track&, std::string problem);
    static void clearMessages(TrackState& state) {
        state.soundProblem.clear();
        state.loadProblem.clear();
        state.message.clear();
        state.failed = false;
    }

    SessionController& owner;
    BackendRegistry& registry;
    Engine& engine;
    const Engine::Clock clock;
    Session session;
    std::map<std::uint64_t, TrackState> states;
    History history;
    Backend* backend = nullptr;
    bool isPlugin = false; // see setPlugin()
    std::string backendProblem; // why the session backend cannot play, or empty (S5, B10)
    PlaybackSettings settings;
    std::shared_ptr<ModelProvider> provider;
    std::string model;
    std::uint64_t revision = 0;
    std::uint64_t sessionNumber = 0;
    std::uint64_t versionChanges = 0;
    std::uint64_t lastGeneration = 0;
    Worker worker;
    RequestThreads requests;
    Explanations explanations{requests}; // F12
};

// --- backend ---

/// The backend for a new session: the one of this session if it is installed, or the first one.
std::string SessionController::Impl::usableBackendId() const {
    const auto installed = registry.all();
    if (registry.find(session.backendId) != nullptr || installed.empty())
        return session.backendId;
    return installed.front()->info().id;
}

void SessionController::Impl::findBackend() {
    backend = registry.find(session.backendId);
    backendProblem.clear();
    if (backend == nullptr) {
        backendProblem = "The backend \"" + session.backendId +
                         "\" is not installed. Select a different backend. The session keeps all versions.";
        return;
    }
    if (const std::string reason = backend->unavailableReason(); !reason.empty())
        backendProblem =
            "The backend " + backend->info().name + " cannot start. Reason: " + asSentence(reason);
}

bool SessionController::Impl::canPlay(const Track& track) const {
    const TrackVersion* version = track.current();
    return backendProblem.empty() && version != nullptr && version->backendId == session.backendId;
}

void SessionController::Impl::changeBackend(const std::string& id) {
    for (Track& track : session.tracks) {
        TrackState& state = states[track.id];
        rememberShownVersion(track, session.backendId);
        stopChanges(state);
        stopReload(state);
        stopMeasurement(state);
        state.instrument.reset();
        clearMessages(state);
        engine.clearProgram(track.slot); // before sendKnobs, see switchVersion
    }
    session.backendId = id;
    findBackend();
    for (Track& track : session.tracks) {
        const int before = track.currentVersion;
        showVersionOf(track, id);
        if (track.currentVersion != before)
            sendKnobs(track);
        startReload(track);
    }
    touch();
}

// --- session ---

void SessionController::Impl::open(Session next) {
    for (Track& track : session.tracks)
        close(track);
    // After all tracks: a solo that goes too early lets the other old tracks sound for a moment.
    for (const Track& track : session.tracks)
        clearMix(track.slot, track.solo);
    states.clear();
    history.clear();
    ++sessionNumber;
    session = std::move(next);
    repair(session);
    findBackend();
    for (Track& track : session.tracks) {
        // The load of the first version for this backend can have failed before the save. The track then
        // still shows a version of a different backend. A track that shows no version stays empty.
        if (track.current() != nullptr)
            showVersionOf(track, session.backendId);
        openTrack(track);
    }
    touch();
}

void SessionController::Impl::close(Track& track) {
    TrackState& state = states[track.id];
    stopChanges(state);
    stopReload(state);
    stopMeasurement(state);
    explanations.cancel(track.id);
    state.instrument.reset();
    engine.releaseSlot(track.slot); // the instrument rings out with its present mix (B8)
}

/// Gives the free slot the values of an empty track. The solo is the most important one, because it silences
/// the other tracks.
void SessionController::Impl::clearMix(int slot, bool wasSolo) {
    const Track defaults;
    engine.setSolo(slot, false);
    engine.setMute(slot, defaults.mute);
    engine.setVolume(slot, static_cast<float>(defaults.volume));
    engine.setPan(slot, static_cast<float>(defaults.pan));
    if (wasSolo)
        report(slot, Param::solo, 0.0);
}

void SessionController::Impl::openTrack(Track& track) {
    states[track.id];
    sendMix(track);
    sendKnobs(track);
    startReload(track);
}

/// The examples do not go through a check: they are a tested part of the backend and have their gain (B3).
Session SessionController::Impl::makeExampleSession() const {
    const std::string id = usableBackendId();
    Session next = makeNewSession(id);
    const Backend* source = registry.find(id);
    auto examples = source != nullptr ? source->examples() : std::vector<TrackVersion>();
    if (examples.empty())
        return next;
    examples.resize(std::min(examples.size(), kExampleTracks));
    next.tracks.clear();
    for (TrackVersion& example : examples) {
        Track track;
        track.id = next.nextTrackId++;
        track.slot = next.freeSlot();
        track.prompt = example.prompt;
        example.backendId = id;
        track.currentVersion = addVersion(track, std::move(example));
        next.tracks.push_back(std::move(track));
    }
    return next;
}

std::uint64_t SessionController::Impl::addTrack(Track track, std::size_t index) {
    const auto place = session.tracks.begin() + static_cast<std::ptrdiff_t>(index);
    const auto added = session.tracks.insert(place, std::move(track));
    const auto id = added->id;
    openTrack(*added);
    touch();
    return id;
}

SessionController::Impl::Removed SessionController::Impl::takeOut(std::size_t index) {
    Track& track = session.tracks[index];
    forgetRepairNote(track); // the track can come back, but the repair stops
    close(track);
    clearMix(track.slot, track.solo);
    const auto state = states.find(track.id);
    if (state->second.audio)
        state->second.audio->job = 0; // its result has no track. See startAudio()
    Removed removed{std::move(track), index, session.backendId, std::move(state->second)};
    states.erase(state);
    session.tracks.erase(session.tracks.begin() + static_cast<std::ptrdiff_t>(index));
    touch();
    return removed;
}

/// Needs a free slot. Returns the id of the track.
std::uint64_t SessionController::Impl::putBack(Removed last) {
    Track& track = last.track;
    if (std::any_of(session.tracks.begin(), session.tracks.end(),
                    [&](const Track& t) { return t.slot == track.slot; }))
        track.slot = session.freeSlot();
    if (last.backendId != session.backendId) {
        rememberShownVersion(track, last.backendId);
        showVersionOf(track, session.backendId);
        clearMessages(last.state); // they are about a version for the other backend
    }
    states[track.id] = std::move(last.state);
    const std::size_t index = std::min(last.index, session.tracks.size());
    return addTrack(std::move(track), index);
}

std::size_t SessionController::Impl::indexOf(std::uint64_t id) const {
    const auto found = std::find_if(session.tracks.begin(), session.tracks.end(),
                                    [&](const Track& t) { return t.id == id; });
    return static_cast<std::size_t>(found - session.tracks.begin());
}

// --- history ---

/// An edit, or the way back from it. The instrument stays, and there is no check. The known load is not
/// correct any more, so update() measures it again after the last edit.
/// Writes the change into the history. If a drag comes back to its start, there is nothing to take back, and
/// the notes are not changed notes for "Reset notes".
void SessionController::Impl::remember(OtherPattern before, PatternData& after, std::uint64_t gesture) {
    if (const PatternData* start = history.startOf(before, gesture)) {
        PatternData same = after;
        same.modelNotes = start->modelNotes;
        if (same == *start) {
            after = std::move(same);
            history.dropNewest();
            return;
        }
    }
    history.add(std::move(before), gesture);
}

void SessionController::Impl::changePattern(Track& track, PatternData data) {
    setPattern(*track.current(), std::move(data));
    TrackState& state = states[track.id];
    countEdit(track);
    if (const auto load = state.loads.find(track.current()->number); load != state.loads.end())
        load->second.isOld = true;
    stopMeasurement(state);
    state.measuresAt = clock() + kMeasureDelay;
    sendPattern(track);
    touch();
}

/// The user changed a knob, a note or a step of the current version. A lock does not change the sound, so the
/// explanation stays correct (F12).
void SessionController::Impl::countEdit(Track& track, bool changesSound) {
    ++states[track.id].edits;
    if (changesSound)
        explanations.markEdited(track);
}

void SessionController::Impl::changeBars(int bars) {
    session.bars = bars;
    sendAllPatterns();
    touch();
}

bool SessionController::Impl::isUsable(const History::Entry& entry) const {
    if (const auto* pattern = std::get_if<OtherPattern>(&entry)) {
        const Track* track = session.find(pattern->trackId);
        return track != nullptr && track->current() != nullptr &&
               track->current()->number == pattern->version;
    }
    if (std::holds_alternative<Removed>(entry))
        return session.freeSlot() >= 0;
    if (const auto* restored = std::get_if<RestoredTrack>(&entry))
        return session.find(restored->trackId) != nullptr;
    return true;
}

/// Makes the change of a usable entry. Returns the entry for the way back, and the track if it is in the
/// session.
std::pair<SessionController::Impl::History::Entry, std::optional<std::uint64_t>>
SessionController::Impl::use(History::Entry entry) {
    if (auto* pattern = std::get_if<OtherPattern>(&entry)) {
        Track& track = *session.find(pattern->trackId);
        OtherPattern back{track.id, pattern->version, patternOf(*track.current())};
        changePattern(track, std::move(pattern->data));
        return {std::move(back), track.id};
    }
    if (const auto* length = std::get_if<OtherBars>(&entry)) {
        const OtherBars back{session.bars};
        changeBars(length->bars);
        return {back, std::nullopt};
    }
    if (auto* removed = std::get_if<Removed>(&entry)) {
        const std::uint64_t id = putBack(std::move(*removed));
        return {RestoredTrack{id}, id};
    }
    return {takeOut(indexOf(std::get<RestoredTrack>(entry).trackId)), std::nullopt};
}

// --- slots of the engine ---

void SessionController::Impl::sendMix(const Track& track) {
    engine.setVolume(track.slot, static_cast<float>(track.volume));
    engine.setPan(track.slot, static_cast<float>(track.pan));
    engine.setMute(track.slot, track.mute);
    engine.setSolo(track.slot, track.solo);
    report(track.slot, Param::volume, track.volume);
    report(track.slot, Param::pan, track.pan);
    report(track.slot, Param::mute, track.mute ? 1.0 : 0.0);
    report(track.slot, Param::solo, track.solo ? 1.0 : 0.0);
}

void SessionController::Impl::sendKnobs(const Track& track) {
    std::array<double, kKnobCount> positions;
    positions.fill(0.5); // also for a place without a knob
    if (const TrackVersion* version = track.current())
        std::transform(version->part.knobs.begin(), version->part.knobs.end(), positions.begin(),
                       [](const Knob& knob) { return knob.toNormalised(knob.value); });
    for (int i = 0; i < kKnobCount; ++i) {
        const double position = positions[static_cast<std::size_t>(i)];
        engine.setKnob(track.slot, i, static_cast<float>(position));
        report(track.slot, knobParam(i), position);
    }
}

Engine::Program SessionController::Impl::makeProgram(const Track& track, const TrackState& state) const {
    const Part& part = track.current()->part;
    return {state.instrument, buildPattern(part, session.scale, session.bars, track.id), part.gain,
            part.knobs, {}};
}

/// The instrument stays: scale, length and edits change only the notes.
void SessionController::Impl::sendPattern(const Track& track) {
    const TrackState& state = states[track.id];
    if (state.instrument)
        engine.setProgram(track.slot, makeProgram(track, state));
}

void SessionController::Impl::sendAllPatterns() {
    for (const Track& track : session.tracks)
        sendPattern(track);
}

// --- jobs ---

Job SessionController::Impl::makeJob(Job::Kind kind, const Track& track, const Part& part) {
    Job job;
    job.kind = kind;
    job.trackId = track.id;
    job.generation = ++lastGeneration;
    job.backend = backend;
    job.part = part;
    job.tempo = session.tempo;
    job.settings = settings;
    return job;
}

void SessionController::Impl::stopReload(TrackState& state) {
    if (state.reload != 0)
        worker.cancel(std::exchange(state.reload, 0));
}

void SessionController::Impl::stop(std::optional<Change>& change) {
    if (change) {
        worker.cancel(change->generation);
        requests.cancel(change->generation);
    }
    change.reset();
}

void SessionController::Impl::stopChanges(TrackState& state) {
    stop(state.change);
    stop(state.modelChange);
}

/// A part that comes from a file or from the examples did not pass a check here. Its load must be measured,
/// or one track can stop the audio of the host.
bool SessionController::Impl::mustMeasure(const std::optional<KnownLoad>& load) const {
    return !load || load->isOld || load->sampleRate != settings.sampleRate;
}

std::optional<KnownLoad> SessionController::Impl::knownLoad(const Track& track, int versionNumber) const {
    const auto& loads = states.at(track.id).loads;
    const auto found = loads.find(versionNumber);
    return found != loads.end() ? std::optional(found->second) : std::nullopt;
}

/// After an edit, the reload also measures the load.
Job SessionController::Impl::makeReload(const Track& track) {
    stopMeasurement(states[track.id]);
    const TrackVersion& version = *track.current();
    Job job = makeJob(Job::Kind::load, track, version.part);
    job.settings.measureLoad = mustMeasure(knownLoad(track, version.number));
    return job;
}

Job SessionController::Impl::makeChangeLoad(const Track& track, const Change& change) {
    Job job = makeJob(Job::Kind::load, track, change.version.part);
    job.settings.measureLoad = mustMeasure(change.load);
    return job;
}

/// Loads the current version, if the track has a version that can play.
void SessionController::Impl::startReload(const Track& track) {
    TrackState& state = states[track.id];
    stopReload(state);
    state.failedLoads.clear();
    if (canPlay(track))
        state.reload = submit(makeReload(track));
}

// --- the load after an edit ---

void SessionController::Impl::stopMeasurement(TrackState& state) {
    state.measuresAt.reset();
    if (state.measurement != 0)
        worker.cancel(std::exchange(state.measurement, 0));
}

/// A track that loads, that waits for a change or that is stopped keeps its time and starts later.
void SessionController::Impl::startMeasurements() {
    for (const Track& track : session.tracks) {
        TrackState& state = states[track.id];
        const bool isReady =
            state.instrument && !state.stopped && state.reload == 0 && !state.change && !state.modelChange;
        if (!state.measuresAt || !isReady || clock() < *state.measuresAt)
            continue;
        state.measuresAt.reset();
        Job job = makeJob(Job::Kind::load, track, track.current()->part);
        job.settings.measureLoad = true;
        state.measurement = submit(std::move(job));
    }
}

/// Empty if the load is not too high for the track.
std::string SessionController::Impl::describeLoadAfterEdit(const LoadResult& load) {
    const bool isHigh = load.cpuLoad > kMaxPartLoad;
    if (!isHigh && !hasHighPeak(load))
        return {};
    return "After your changes, the track needs " + percent(isHigh ? load.cpuLoad : load.peakLoad) +
           " of the processor time. The audio can have breaks. Use fewer notes or slower retrigs.";
}

/// An empty text removes the message of the measurement before. A problem also removes the message of a
/// failure, because the failure is older and would hide it. Returns true if the status changed.
bool SessionController::Impl::tellLoadProblem(const Track& track, std::string problem) {
    TrackState& state = states[track.id];
    const bool hidesProblem = !problem.empty() && state.failed;
    if (hidesProblem) {
        state.message.clear();
        state.failed = false;
    }
    return assign(state.loadProblem, std::move(problem)) || hidesProblem;
}

/// True if the user edited the version of the job after its last measurement. Such a version plays on, also
/// if it needs too much time: only the user can decide what to change. An adapted version gets the edits of
/// its source (F4).
bool SessionController::Impl::wasEdited(const Track& track, const JobResult& result) const {
    const TrackState& state = states.at(track.id);
    if (state.reload == result.generation) {
        const auto known = knownLoad(track, track.current()->number);
        return known && known->isOld && !state.stopped;
    }
    for (const std::optional<Change>* change : {&state.change, &state.modelChange})
        if (*change && (*change)->generation == result.generation)
            return (*change)->load && (*change)->load->isOld;
    return false;
}

/// The track plays on with its instrument, also if the load is too high. The instrument of the measurement
/// goes away with the result.
void SessionController::Impl::finishMeasurement(const Track& track, const JobResult& result) {
    TrackState& state = states[track.id];
    state.measurement = 0;
    if (!result.load.instrument) { // the known load stays old, so the next load measures again
        if (tellLoadProblem(track, "After your changes, the track did not load in a test. Reason: " +
                                       asSentence(result.load.error) +
                                       " It plays on, but it can be silent when you open the session again."))
            touch();
        return;
    }
    const std::string loadMessage = describeHighLoad();
    state.loads[track.current()->number] = {result.settings.sampleRate, result.load.cpuLoad};
    const bool isNewProblem = tellLoadProblem(track, describeLoadAfterEdit(result.load));
    if (isNewProblem || describeHighLoad() != loadMessage)
        touch();
}

std::optional<Change>& SessionController::Impl::place(TrackState& state, const Change& change) {
    return change.model ? state.modelChange : state.change;
}

/// A reload of the current version continues, because the change can fail.
void SessionController::Impl::startChange(const Track& track, Change change) {
    TrackState& state = states[track.id];
    std::optional<Change>& target = place(state, change);
    stop(target);
    if (change.stage == Change::Stage::check)
        change.generation = submit(makeJob(Job::Kind::check, track, partForCheck(change)));
    else if (change.stage == Change::Stage::load)
        change.generation = submit(makeChangeLoad(track, change));
    else
        sendRequest(track, change);
    target = std::move(change);
    state.message = workNote(track);
    state.failed = false;
    touch();
}

void SessionController::Impl::applyResults() {
    for (JobResult& result : worker.takeResults())
        apply(std::move(result));
    for (RequestResult& result : requests.takeResults())
        applyAnswer(std::move(result));
}

/// A result is out of date if no track waits for its generation. Its instrument is then unloaded here.
void SessionController::Impl::apply(JobResult result) {
    Track* track = session.find(result.trackId);
    if (track == nullptr)
        return;
    TrackState& state = states[track->id];
    if (state.measurement == result.generation) {
        finishMeasurement(*track, result);
        return;
    }
    if (wasEdited(*track, result)) {
        // finishReload() or switchVersion() tells a high load.
    } else if (result.load.instrument && result.load.cpuLoad > kMaxPartLoad) {
        result.load.instrument.reset();
        result.load.error = "The part needs " + percent(result.load.cpuLoad) +
                            " of the processor time that is available. Use fewer notes or simpler code.";
    } else if (result.load.instrument && hasHighPeak(result.load)) {
        result.load.instrument.reset();
        result.load.error = "The part needs too much processor time in some short moments. The audio would "
                            "have a break each time. Use fewer notes or simpler code.";
    }
    if (state.reload == result.generation) {
        finishReload(*track, std::move(result));
        return;
    }
    for (std::optional<Change>* place : {&state.change, &state.modelChange}) {
        if (!*place || (*place)->generation != result.generation)
            continue;
        Change change = std::move(**place);
        place->reset();
        if (change.stage == Change::Stage::check)
            finishCheck(*track, std::move(change), result);
        else
            finishChange(*track, std::move(change), std::move(result));
        return;
    }
}

void SessionController::Impl::finishReload(const Track& track, JobResult result) {
    TrackState& state = states[track.id];
    const int number = track.current()->number;
    const std::string loadMessage = describeHighLoad();
    bool isNewProblem = false;
    state.reload = 0;
    const bool wasPlaying = state.instrument != nullptr && !state.stopped;
    state.instrument = std::move(result.load.instrument);
    state.stopped = false;
    state.soundProblem.clear();
    if (state.instrument) {
        correctNoSoundMessage(track);
        if (result.settings.measureLoad) {
            const bool isOld = state.measuresAt.has_value(); // an edit during the load
            state.loads[number] = {result.settings.sampleRate, result.load.cpuLoad, isOld};
            isNewProblem = tellLoadProblem(track, describeLoadAfterEdit(result.load));
        }
        engine.setProgram(track.slot, makeProgram(track, state));
        if (!wasPlaying || isNewProblem || describeHighLoad() != loadMessage)
            touch();
        return;
    }
    engine.clearProgram(track.slot);
    state.loads.erase(number); // see wasEdited(): this version does not play any more
    std::string problem = versionName(*track.current()) +
                          " did not load. Reason: " + asSentence(result.load.error) +
                          " The track has no sound. Select the version to try again.";
    state.failedLoads[result.settings.sampleRate] = problem;
    tellSoundProblem(track, std::move(problem));
}

/// The numbers of the versions that the changes of the track still need. They must stay in the list.
std::vector<int> SessionController::Impl::versionsInUse(const Track& track) const {
    std::vector<int> numbers;
    const TrackState& state = states.at(track.id);
    for (const std::optional<Change>* change : {&state.change, &state.modelChange})
        if (*change)
            addVersionsOf(**change, numbers);
    if (const int explained = explanations.explainedVersion(track.id); explained != 0)
        numbers.push_back(explained);
    return numbers;
}

/// Puts the version of the change into the list, and returns its index. Its source also stays: the message
/// can tell the user that the locks are only there (F7).
int SessionController::Impl::addNewVersion(Track& track, Change& change) const {
    std::vector<int> numbers = versionsInUse(track);
    addVersionsOf(change, numbers);
    return addVersion(track, std::move(change.version), numbers);
}

/// The version that was current when the change started. If the user selected a different version since then,
/// its locks do not count: its knobs can have a different meaning. Null if there is no such version.
const TrackVersion* SessionController::Impl::lockSource(const Track& track, const Change& change) {
    const int index = change.keepsLocks ? indexOfVersion(track, change.lockVersion) : -1;
    return index >= 0 ? &track.versions[static_cast<std::size_t>(index)] : nullptr;
}

/// The same, but null if the source has a different number of knobs than the new part. A place then has a
/// different meaning, so no lock goes into the new part (F7).
const TrackVersion* SessionController::Impl::fittingLockSource(const Track& track, const Change& change) {
    const TrackVersion* source = lockSource(track, change);
    const bool fits = source != nullptr && source->part.knobs.size() == change.version.part.knobs.size();
    return fits ? source : nullptr;
}

/// K4: a knob that the user locked after the import keeps its meaning, range and value. The new code does not
/// know this knob, so the part needs a new check with it. Returns true if there is such a knob.
///
/// A knob that the user unlocks during the check stays in the new part, because the code was checked with it.
/// The new part has the knob without a lock.
bool SessionController::Impl::addNewLocks(const Track& track, Change& change) {
    const TrackVersion* source = fittingLockSource(track, change);
    if (source == nullptr)
        return false;
    bool found = false;
    for (std::size_t i = 0; i < source->part.knobs.size(); ++i) {
        if (change.lockedKnobs[i] || !source->part.knobs[i].locked)
            continue;
        change.lockedKnobs[i] = found = true;
        replaceKnob(change.version.part, i, source->part.knobs[i]);
    }
    return found;
}

/// F3: the half that the preset does not have comes from the source of this moment. The gain is the one of
/// the check. Returns true if the composition changed.
bool SessionController::Impl::joinAgain(const TrackVersion& source, const Scale& sessionScale,
                                        Change& change) {
    JoinResult joined = joinPreset(*change.preset, &source, sessionScale);
    joined.version.part.gain = change.version.part.gain;
    const bool changed = copyComposition(change.version, joined.version);
    change.version = std::move(joined.version);
    change.importNote = std::move(joined.note);
    return changed;
}

/// K4, F3, F4: the user can edit the source until the new version plays or goes into the list. An edit of the
/// notes has no check, as in the source, so the load is measured again (F6).
void SessionController::Impl::copyEdits(const Track& track, Change& change) const {
    // The user can move or unlock a locked knob. The new version gets its last state (K4). The notes come
    // after the knobs, because a locked knob keeps its step values.
    if (const TrackVersion* source = fittingLockSource(track, change))
        for (std::size_t i = 0; i < source->part.knobs.size(); ++i)
            if (change.lockedKnobs[i])
                replaceKnob(change.version.part, i, source->part.knobs[i]);
    bool changed = false;
    if (const int index = indexOfVersion(track, change.sourceVersion); index >= 0)
        changed = joinAgain(track.versions[static_cast<std::size_t>(index)], session.scale, change);
    else if (const TrackVersion* source = change.keepsNotes ? lockSource(track, change) : nullptr)
        changed = copyComposition(change.version, *source);
    if (changed && change.load)
        change.load->isOld = true;
}

/// F4: the state of the source when the new version plays counts, because the user can edit it until then. In
/// the repair of a silent knob (K7), the source is the first adapted version. It already lost the settings of
/// the original source, so the text about them stays.
void SessionController::Impl::noteLostSteps(const Track& track, Change& change) {
    if (!change.model || !change.model->adaptation || change.keepsNotes)
        return;
    const TrackVersion* source = lockSource(track, change);
    if (std::string note = source != nullptr ? describeLostSteps(*source) : std::string(); !note.empty())
        change.model->lostStepsNote = std::move(note);
}

/// F7: what the new version does not get from its source, because the number of knobs is different. The
/// source counts as it is at this moment.
KnobLosses SessionController::Impl::knobLosses(const Track& track, const Change& change) {
    const Part& part = change.version.part;
    KnobLosses losses;
    if (const TrackVersion* source = lockSource(track, change);
        source != nullptr && source->part.knobs.size() != part.knobs.size())
        losses = {source->number, hasLocks(source->part), change.keepsNotes && hasStepValues(source->part)};
    if (const int index = indexOfVersion(track, change.sourceVersion); index >= 0) { // a preset has no locks
        const TrackVersion& source = track.versions[static_cast<std::size_t>(index)];
        const bool keepsNotes = !change.preset->composition && countNotes(source.part) > 0;
        if (keepsNotes && source.part.knobs.size() != part.knobs.size())
            losses = {source.number, false, hasStepValues(source.part)};
    }
    return losses;
}

/// F7: the sentences about the number of knobs. As for the lost steps, this is the moment at which the new
/// version starts to play, and the text stays for the repaired version (K7).
void SessionController::Impl::noteKnobCount(const Track& track, Change& change) const {
    if (!change.isNew)
        return;
    const Part& part = change.version.part;
    KnobLosses losses = knobLosses(track, change);
    const TrackVersion* current = track.current();
    losses.automation =
        isPlugin && current != nullptr && !current->part.knobs.hasPages() && part.knobs.hasPages();
    if (std::string note = describeKnobLosses(part, losses); !note.empty())
        (change.model ? change.model->knobCountNote : change.knobCountNote) = std::move(note);
}

/// The check needs notes. If the source of an adaptation has none, a test pattern shows how the sound works.
/// Only the check gets this pattern.
Part SessionController::Impl::partForCheck(const Change& change) const {
    if (!change.keepsNotes || countNotes(change.version.part) > 0)
        return change.version.part;
    TrackVersion version = change.version;
    setPattern(version, makeTestPattern(version.part.pitched, session.scale));
    return version.part;
}

void SessionController::Impl::finishCheck(Track& track, Change change, const JobResult& result) {
    // After an edit, the repaired part goes only into the list, so new locks are not for it.
    const bool isForList = change.model && change.model->first && !canReplaceFirst(track, change);
    if (!isForList && addNewLocks(track, change)) {
        startChange(track, std::move(change)); // the same stage again
        return;
    }
    if (!result.check.ok) {
        const std::string reason = asSentence(result.check.error);
        repairOrFail(track, std::move(change), reason,
                     "The new part did not pass the check. Reason: " + reason);
        return;
    }
    if (std::isfinite(result.check.gain) && result.check.gain > 0.0)
        change.version.part.gain = result.check.gain;
    change.load = {result.settings.sampleRate, result.check.cpuLoad};
    const Part& part = change.version.part;
    change.checkNote = describeKnobEffects(part, result.check);
    const std::vector<std::size_t> silent = knobsWith(KnobEffect::silent, part, result.check);
    const auto silentKnobs = std::ssize(silent);
    if (change.model && change.model->first && silentKnobs >= change.model->first->silentKnobs) {
        endRepair(track, *change.model, "is not better.");
        return;
    }
    if (isForList) {
        addToList(track, std::move(change));
        return;
    }
    if (change.model && !change.model->isRepair) {
        change.model->silentKnobs = silentKnobs;
        change.model->knobProblem = describeSilentKnobsForModel(part, silent);
    }
    copyEdits(track, change);
    change.stage = Change::Stage::load;
    startChange(track, std::move(change));
}

void SessionController::Impl::finishChange(Track& track, Change change, JobResult result) {
    const bool isKnobRepair = change.model && change.model->first;
    if (isKnobRepair && !canReplaceFirst(track, change)) {
        addToList(track, std::move(change));
        return;
    }
    if (addNewLocks(track, change)) { // the user locked a knob during the load
        change.stage = Change::Stage::check;
        startChange(track, std::move(change));
        return;
    }
    if (result.load.instrument) {
        if (result.settings.measureLoad)
            change.load = {result.settings.sampleRate, result.load.cpuLoad};
        noteLostSteps(track, change);
        noteKnobCount(track, change);
        if (isKnobRepair) {
            change.stage = Change::Stage::wait;
            change.loaded = std::move(result.load.instrument);
            const double loopSeconds = loopBeats(track) * 60.0 / session.tempo;
            change.waitsUntil = clock() + static_cast<std::int64_t>(kMaxLoopsToWait * loopSeconds * 1e9);
            states[track.id].modelChange = std::move(change); // see playRepairedParts
            return;
        }
        std::optional<Generation> generation = change.model;
        const int source = change.keepsLocks ? change.lockVersion : 0;
        switchVersion(track, std::move(change), std::move(result.load.instrument));
        tellLoadProblem(track, describeLoadAfterEdit(result.load)); // only for a version with edits
        if (generation && generation->silentKnobs > 0)
            startKnobRepair(track, std::move(*generation), source);
        return;
    }
    // A new version passed its check, so it stays in the list and the user can try it again (G7). A version
    // from the list has no message about its knobs, so the user must read it now (F7).
    std::string knobNote;
    if (change.isNew) {
        TrackState& state = states[track.id];
        ++versionChanges;
        copyEdits(track, change);
        knobNote = describeKnobLosses(change.version.part, knobLosses(track, change));
        const int index = addNewVersion(track, change);
        change.version = track.versions[static_cast<std::size_t>(index)];
        if (change.load)
            state.loads[change.version.number] = *change.load;
    }
    std::string message =
        versionName(change.version) + " did not load. Reason: " + asSentence(result.load.error);
    append(message, knobNote);
    fail(track, change, message);
}

/// The order of the calls to the engine is important. The engine applies the knob positions to the instrument
/// that is current at the start of a block, and a block can start between two calls.
/// 1. clearProgram: the old instrument rings out. The engine does not change its knobs any more, so the old
///    sound cannot jump to the positions of the new version.
/// 2. The knobs, to the engine and to the host parameters.
/// 3. setProgram: the new instrument starts with its own knob positions, also if the audio thread writes the
///    old positions again before it takes the program.
/// Usually all three calls are between two blocks, and the engine takes only the last program. If not, the
/// new version starts one block later.
void SessionController::Impl::switchVersion(Track& track, Change change, std::unique_ptr<Instrument> loaded) {
    const int number = change.version.number;
    if (!change.isNew && indexOfVersion(track, number) < 0) { // versionsInUse() prevents this
        fail(track, change, versionName(change.version) + " is not in the list any more.");
        return;
    }
    TrackState& state = states[track.id];
    ++versionChanges;
    stopReload(state);
    stopMeasurement(state);
    copyEdits(track, change);
    // The prompt follows the version, but text that the user typed must not get lost.
    if (const TrackVersion* old = track.current();
        old != nullptr && !change.newPrompt && track.prompt == old->prompt)
        change.newPrompt = change.version.prompt;
    if (change.newPrompt)
        track.prompt = *change.newPrompt;
    track.currentVersion = change.isNew ? addNewVersion(track, change) : indexOfVersion(track, number);
    if (change.load) {
        state.loads[track.current()->number] = *change.load;
        if (change.load->isOld) // an edit during the load
            state.measuresAt = clock() + kMeasureDelay;
    }
    std::erase_if(state.loads, [&](const auto& entry) { return indexOfVersion(track, entry.first) < 0; });
    state.failedLoads.clear();
    state.instrument = std::move(loaded);
    state.stopped = false;
    state.soundProblem.clear();
    state.loadProblem.clear();
    if (!track.adapt && track.current()->origin != VersionOrigin::example)
        track.adapt = true; // F4: the first sound. From now on, only the user changes the choice

    Engine::Program program = makeProgram(track, state);
    engine.clearProgram(track.slot);
    program.knobChange.emplace();
    program.knobChange->from = engine.knobPositions(track.slot);
    sendKnobs(track);
    program.knobChange->to = engine.knobPositions(track.slot);
    engine.setProgram(track.slot, std::move(program));
    std::string note = change.model ? std::move(change.model->promptNote) : std::string();
    if (change.model) {
        append(note, change.model->audioNote);
        append(note, change.model->harmonyNote);
        append(note, change.model->lostStepsNote);
        append(note, change.model->knobCountNote);
    }
    append(note, change.knobCountNote);
    append(note, change.importNote);
    append(note, change.checkNote);
    append(note, workNote(track)); // a generation can continue after the user selected a version
    tell(track, std::move(note), false);
}

void SessionController::Impl::findStoppedInstruments() {
    for (const Track& track : session.tracks) {
        TrackState& state = states[track.id];
        if (!state.instrument)
            continue;
        const bool isSilent = state.instrument->failed() || engine.stoppedByOverload(track.slot);
        if (state.stopped && !isSilent) { // the host did a reset after a runtime error
            state.stopped = false;
            state.soundProblem.clear();
            correctNoSoundMessage(track);
            touch();
        }
        if (state.stopped || !isSilent)
            continue;
        const std::string version = versionName(*track.current());
        if (state.instrument->failed()) {
            state.stopped = true;
            tellSoundProblem(
                track, version + " stopped because of a runtime error. Select the version to load it again.");
        } else {
            state.stopped = true;
            tellSoundProblem(
                track, version + " stopped, because the tracks together needed more processor time than "
                                 "the computer has, and this track needed the most. Remove a track, or "
                                 "use a simpler part. Then select this version to start it again.");
        }
    }
}

/// Information for the user before the audio has breaks, or an empty text. A muted track counts also, because
/// it continues to play. This does not reject a part: the limit depends on the other tracks, so nobody can
/// correct the part.
std::string SessionController::Impl::describeHighLoad() const {
    double total = 0.0;
    double highest = 0.0;
    const Track* worst = nullptr;
    for (const Track& track : session.tracks) {
        const auto state = states.find(track.id);
        if (state == states.end() || !state->second.instrument || state->second.stopped ||
            track.current() == nullptr)
            continue;
        const auto known = knownLoad(track, track.current()->number);
        const double load = known && std::isfinite(known->load) ? known->load : 0.0;
        total += load;
        if (load > highest) {
            highest = load;
            worst = &track;
        }
    }
    if (total <= kHighSessionLoad || worst == nullptr)
        return {};
    return "The tracks together need " + percent(total) +
           " of the processor time. The audio can have breaks. The most expensive track is \"" +
           worst->current()->part.title + "\" with " + percent(highest) +
           ". Remove a track, or use a simpler part.";
}

// --- generation ---

/// Regenerate uses the same text again, and then the first step would only cost time. The text of a version
/// that a model wrote has no names, also after the session was saved and opened.
bool SessionController::Impl::needsNameCheck(const Track& track) const {
    if (states.at(track.id).cleanPrompt == track.prompt)
        return false;
    return std::none_of(track.versions.begin(), track.versions.end(), [&](const TrackVersion& version) {
        return hasExaminedText(version) && version.prompt == track.prompt;
    });
}

void SessionController::Impl::sendRequest(const Track& track, Change& change) {
    const Generation& generation = *change.model;
    ModelRequest request;
    request.model = generation.model;
    RequestSource source{RequestStep::write, track.slot + 1, {}};
    if (track.current() != nullptr)
        source.trackTitle = track.current()->part.title;
    if (change.stage == Change::Stage::read) {
        source.step = RequestStep::names;
        request.system = nameInstructions();
        request.prompt = nameRequest(generation.userPrompt);
        request.schema = nameSchema();
        request.isSimple = true;
    } else {
        request.system = writingInstructions(backend->referenceText());
        request.prompt = partRequest(track, change);
        request.schema = partSchema();
        if (generation.isRepair)
            source.step = RequestStep::repair;
        if (generation.audio && !generation.isRepair) // a repair corrects the code (F5)
            request.clip = generation.audio->clip;
    }
    change.generation = ++lastGeneration;
    requests.submit(track.id, change.generation, generation.provider, std::move(request), std::move(source));
}

/// The locked knobs of this moment, because the user can lock a knob between the first request and the
/// repair. readPart() then puts the same knobs into the answer (K4). A sound with a different number of knobs
/// than the answer keeps its locks for itself (F7).
std::string SessionController::Impl::partRequest(const Track& track, const Change& change) {
    const Generation& generation = *change.model;
    std::string text = generation.request;
    if (const TrackVersion* source = lockSource(track, change))
        text += describeLockedKnobs(source->part);
    if (!generation.isRepair)
        return text;
    return repairRequest(text, generation.repairReason, generation.answer, answerFormat(generation).notes);
}

/// The session at this moment counts: the user can change it while the model reads the prompt.
void SessionController::Impl::startWriting(const Track& track, Change change) {
    Generation& generation = *change.model;
    const TrackVersion* source = lockSource(track, change); // versionsInUse() keeps it in the list
    if (source == nullptr)
        generation.adaptation.reset();
    const auto& audio = generation.audio;
    const bool isEmpty = audio && generation.prompt.empty(); // F5
    generation.request = writingRequest(
        session, track, isEmpty ? emptyPromptFor(audio->mode, audioTask(generation)) : generation.prompt,
        [this](const TrackCode& code) { return backend != nullptr ? backend->harmonyNote(code) : std::string(); });
    generation.harmonyNote = describeMissingHarmony(tracksAboveHarmonyLimit(session, track));
    generation.bars = newPartBars(session);
    generation.scale = session.scale;
    int steps = generation.bars * kStepsPerBar;
    if (generation.adaptation) {
        describeSource(*source, generation);
        steps = generation.adaptation->steps;
    }
    if (audio)
        generation.request += describeAudio(audio->values, session,
                                            static_cast<double>(steps) * kBeatsPerBar / kStepsPerBar,
                                            audio->mode, audioTask(generation));
    change.stage = Change::Stage::write;
    startChange(track, std::move(change));
}

/// F4: adds the current sound to the request.
void SessionController::Impl::describeSource(const TrackVersion& source, Generation& generation) const {
    const bool isExamined = hasExaminedText(source);
    const Part& part = source.part;
    NoteCycle cycle = makeNoteCycle(part, session.scale, session.bars);
    Adaptation& adaptation = *generation.adaptation;
    adaptation.sentNotes = cycle.notes;
    adaptation.steps = playedSteps(part, session.bars);
    adaptation.bars = std::min(part.bars, session.bars);
    adaptation.adaptedFrom = isExamined ? source.adaptedFrom.value_or(source.prompt) : std::string();
    generation.request +=
        describeCurrentSound({source, isExamined ? part.code : backend->withoutComments(part.code),
                              std::move(cycle), adaptation.keepsComposition});
}

/// An answer is out of date if no track waits for it.
void SessionController::Impl::applyAnswer(RequestResult result) {
    Track* track = session.find(result.trackId);
    if (track == nullptr)
        return;
    using Outcome = Explanations::Outcome;
    if (const Outcome outcome = explanations.apply(*track, result); outcome != Outcome::notWanted) {
        if (outcome == Outcome::explained)
            ++versionChanges;
        touch();
        return;
    }
    TrackState& state = states[track->id];
    if (!state.modelChange || state.modelChange->generation != result.generation)
        return;
    Change change = std::move(*state.modelChange);
    state.modelChange.reset();
    if (!result.answer.error.empty()) {
        fail(*track, change, asSentence(result.answer.error));
    } else if (change.stage == Change::Stage::read) {
        finishReading(*track, std::move(change), result.answer);
    } else {
        finishWriting(*track, std::move(change), std::move(result.answer));
    }
}

void SessionController::Impl::finishReading(Track& track, Change change, const ModelAnswer& answer) {
    Generation& generation = *change.model;
    NameAnswer names = parseNameAnswer(answer.text, generation.userPrompt);
    if (!names.ok) { // the original text can have names, so it must not go to the next step (G2)
        fail(track, change, "The model did not give a usable answer when it read the prompt. Try again.");
        return;
    }
    generation.prompt = std::move(names.prompt);
    states[track.id].cleanPrompt = generation.prompt;
    if (names.replaced) {
        generation.promptNote = "GrooveLM replaced the names of artists or songs in the prompt with a "
                                "description of their sound.";
        if (track.prompt == generation.userPrompt) { // if not, the user already types a new text
            track.prompt = generation.prompt;
            ++versionChanges;
        }
    }
    startWriting(track, std::move(change));
}

void SessionController::Impl::finishWriting(const Track& track, Change change, ModelAnswer answer) {
    Generation& generation = *change.model;
    generation.answer = std::move(answer.text);
    if (generation.audio && generation.audio->clip && !generation.isRepair && !answer.usedAudio)
        generation.audioNote =
            "The model got only the measured values of the audio file. It did not get the audio.";
    change.version.prompt = generation.prompt;
    change.version.provider = generation.provider->name();
    change.version.model = answer.model.empty() ? generation.model : std::move(answer.model);
    change.version.origin = generation.isRepair ? VersionOrigin::repaired : VersionOrigin::generated;
    if (generation.adaptation)
        change.version.adaptedFrom = generation.adaptation->adaptedFrom;
    std::string error;
    if (!readPart(track, change, generation.answer, answerFormat(generation), error)) {
        repairOrFail(track, std::move(change), error,
                     "GrooveLM cannot use the answer of the model. Reason: " + error);
        return;
    }
    change.stage = Change::Stage::check;
    startChange(track, std::move(change));
}

PartImportOptions SessionController::Impl::answerFormat(const Generation& generation) {
    PartImportOptions format{generation.bars, generation.scale, std::nullopt, false};
    if (const auto& adaptation = generation.adaptation) {
        format.notes = adaptation->keepsComposition ? NotesRule::ignored : NotesRule::emptyKeeps;
        format.hasLegacyBars = adaptation->steps > kMaxSteps;
    }
    return format;
}

/// Puts the part from the JSON text and the locked knobs of the track (K4) into the change.
bool SessionController::Impl::readPart(const Track& track, Change& change, const std::string& json,
                                       const PartImportOptions& format, std::string& error) const {
    PartImportOptions options = format;
    change.lockedKnobs = {};
    const TrackVersion* version = lockSource(track, change);
    if (version != nullptr)
        options.currentKnobs = version->part.knobs;
    PartImportResult parsed = parsePart(json, options);
    if (!parsed.part) {
        error = asSentence(parsed.error);
        return false;
    }
    change.isNew = true;
    change.version.backendId = session.backendId;
    change.version.part = std::move(*parsed.part);
    if (const TrackVersion* source = fittingLockSource(track, change)) // the size is known only now
        for (std::size_t i = 0; i < source->part.knobs.size(); ++i)
            change.lockedKnobs[i] = source->part.knobs[i].locked;
    if (!change.model && !parsed.prompt.empty()) // a part from the clipboard brings its prompt
        change.newPrompt = change.version.prompt = parsed.prompt;
    change.importNote.clear();
    if (change.model && change.model->adaptation && version != nullptr) {
        error = useNotes(change, *version, parsed);
        if (!error.empty() || change.keepsNotes)
            return error.empty();
    }
    append(change.importNote, describeRemovedNotes(parsed, change.version.part.bars));
    if (parsed.hasTooManyNotes)
        append(change.importNote, "The text has more than 400 notes. GrooveLM uses only the first 400.");
    return true;
}

/// F4: the adapted version gets the composition of its source, or it keeps the new notes of the answer and
/// gets only the length of its source. A model that repeats the notes did not want to change them. Returns
/// the problem, or an empty text.
std::string SessionController::Impl::useNotes(Change& change, const TrackVersion& source,
                                              const PartImportResult& parsed) {
    const Generation& generation = *change.model;
    const Adaptation& adaptation = *generation.adaptation;
    Part& part = change.version.part;
    change.version.modelNotes.reset();
    restoreUnits(part, source.part);
    change.keepsNotes =
        parsed.keepsNotes || (parsed.removedNotes == 0 && !parsed.hasTooManyNotes &&
                              hasSameNotes(part.notes, adaptation.sentNotes));
    if (change.keepsNotes) {
        copyComposition(change.version, source);
        part.mixed = source.part.mixed; // the model changed the sound, but not its kind (F3)
        return {};
    }
    part.scale = generation.scale;
    part.bars = adaptation.bars;
    part.steps = adaptation.steps;
    part.mutedSteps.clear(); // the answer format has no mutes
    if (countNotes(part) == 0)
        return "The track has no usable notes in its " + displayLength(part.steps) + ".";
    return {};
}

/// G6: the model gets the reason one time. `error` is for the model, `message` for the user.
void SessionController::Impl::repairOrFail(const Track& track, Change change, const std::string& error,
                                           const std::string& message) {
    if (change.model && !change.model->isRepair) {
        change.model->isRepair = true;
        change.model->repairReason = error;
        change.stage = Change::Stage::write;
        startChange(track, std::move(change));
        return;
    }
    const bool isLast = change.model && !change.model->first;
    fail(track, change, isLast ? message + " The model already corrected the part one time." : message);
}

/// K7: the current version plays while the model repairs it. `source` gave the locks of this version, or 0.
void SessionController::Impl::startKnobRepair(const Track& track, Generation generation, int source) {
    const TrackState& state = states[track.id];
    const TrackVersion& version = *track.current();
    // The message of switchVersion() also names the silent knobs.
    generation.first = {version.number, source, std::exchange(generation.silentKnobs, 0), state.message,
                        state.edits};
    generation.promptNote.clear(); // a part of the message
    generation.isRepair = true;
    generation.repairReason =
        generation.knobProblem +
        " GrooveLM compared the sound at the minimum and at the maximum of each knob, also with the other "
        "knobs "
        "in the middle of their ranges. The usual reasons are: no code uses the knob, its layer is too "
        "quiet, or no note of the first two bars uses it. Correct the code so that each knob clearly changes "
        "the sound.";
    Change change;
    change.stage = Change::Stage::write;
    change.keepsLocks = true;
    change.lockVersion = version.number;
    change.model = std::move(generation);
    startChange(track, std::move(change));
}

/// False if the user selected a different version or changed a knob, a note or a step. The repaired part
/// would then undo this work.
bool SessionController::Impl::canReplaceFirst(const Track& track, const Change& change) const {
    const TrackState& state = states.at(track.id);
    const FirstVersion& first = *change.model->first;
    return !state.change && track.current() != nullptr && track.current()->number == first.number &&
           state.edits == first.edits;
}

void SessionController::Impl::addToList(Track& track, Change change) {
    ++versionChanges;
    copyEdits(track, change);
    const int index = addNewVersion(track, change);
    const TrackVersion& version = track.versions[static_cast<std::size_t>(index)];
    if (change.load)
        states[track.id].loads[version.number] = *change.load;
    tell(track,
         versionName(version) +
             " is the repaired part. It is only in the list, because you changed the track "
             "during the repair.",
         false);
}

void SessionController::Impl::playRepairedParts() {
    for (Track& track : session.tracks) {
        TrackState& state = states[track.id];
        if (!state.modelChange || state.modelChange->stage != Change::Stage::wait)
            continue;
        const bool canReplace = canReplaceFirst(track, *state.modelChange);
        if (canReplace && !isLoopStartNear(track) && clock() < state.modelChange->waitsUntil)
            continue;
        Change change = std::move(*state.modelChange);
        state.modelChange.reset();
        if (canReplace) {
            auto loaded = std::move(change.loaded);
            switchVersion(track, std::move(change), std::move(loaded));
        } else {
            addToList(track, std::move(change));
        }
    }
}

/// Each track repeats its own length (T6).
double SessionController::Impl::loopBeats(const Track& track) const {
    const TrackVersion* version = track.current();
    const int steps = version != nullptr ? playedSteps(version->part, session.bars) : 0;
    return static_cast<double>(steps) * kBeatsPerBar / kStepsPerBar;
}

/// Also true if the transport does not run.
bool SessionController::Impl::isLoopStartNear(const Track& track) const {
    const double position = engine.playPosition();
    const double length = loopBeats(track);
    if (position < 0.0 || !(length > 0.0))
        return true;
    return length - std::fmod(position, length) <= kSecondsBeforeLoop * session.tempo / 60.0;
}

void SessionController::Impl::fail(const Track& track, const Change& change, const std::string& message) {
    if (change.model && change.model->first) {
        endRepair(track, *change.model, "did not work. " + message);
        return;
    }
    std::string text = change.model ? change.model->promptNote : std::string();
    append(text, message);
    append(text, whatContinues(track));
    tell(track, std::move(text), true);
}

/// The version from before the repair continues. This is not a failure of the track.
void SessionController::Impl::endRepair(const Track& track, const Generation& generation,
                                        const std::string& result) {
    const FirstVersion& first = *generation.first;
    const bool plays = track.current() != nullptr && track.current()->number == first.number;
    std::string text = plays ? first.note : std::string();
    append(text, "The repair of version " + std::to_string(first.number) + " " + result);
    tell(track, std::move(text), false);
}

/// What the user must know while a generation runs, or an empty text.
std::string SessionController::Impl::workNote(const Track& track) const {
    const TrackState& state = states.at(track.id);
    if (!state.modelChange)
        return {};
    const Generation& generation = *state.modelChange->model;
    if (!generation.first)
        return generation.promptNote;
    const bool plays = track.current() != nullptr && track.current()->number == generation.first->number;
    std::string text = plays ? generation.first->note : std::string();
    append(text, repairNote(track));
    return text;
}

/// The sentence about a repair of a version that already plays (K7), or an empty text.
std::string SessionController::Impl::repairNote(const Track& track) const {
    const TrackState& state = states.at(track.id);
    if (!state.modelChange || !state.modelChange->model->first)
        return {};
    const int first = state.modelChange->model->first->number;
    const std::string number = std::to_string(first);
    if (track.current() == nullptr || track.current()->number != first)
        return "GrooveLM repairs version " + number + ".";
    return "GrooveLM repairs the part while version " + number + " plays.";
}

/// The other sentences of the message are about the version, so they stay correct after the end of the
/// repair.
void SessionController::Impl::forgetRepairNote(const Track& track) {
    std::string& message = states[track.id].message;
    const std::string note = repairNote(track);
    if (note.empty() || !message.ends_with(note))
        return;
    message.resize(message.size() - note.size());
    if (message.ends_with(' '))
        message.pop_back();
}

/// Also in the check and in the load, because a repair can come after them. The changes of the user continue.
void SessionController::Impl::stopModelWork() {
    if (explanations.cancelAll())
        touch();
    for (const Track& track : session.tracks) {
        TrackState& state = states[track.id];
        if (!state.modelChange)
            continue;
        stop(state.modelChange);
        tell(track, "Cancelled. " + whatContinues(track), false);
    }
}

/// G10. The check and the load are short, so only the requests have a limit.
void SessionController::Impl::stopLateRequests() {
    if (explanations.stopLate(clock()))
        touch();
    for (const Track& track : session.tracks) {
        TrackState& state = states[track.id];
        if (!state.modelChange || state.modelChange->stage > Change::Stage::write ||
            clock() < state.modelChange->model->deadline)
            continue;
        const Change change = std::move(*state.modelChange);
        requests.cancel(change.generation);
        state.modelChange.reset();
        fail(track, change, "The model did not finish the track in 150 seconds. Try again.");
    }
}

// --- status ---

TrackPhase SessionController::Impl::phase(const Track& track, const TrackState& state) const {
    if (!backendProblem.empty())
        return TrackPhase::unavailable;
    if (state.modelChange && state.modelChange->model->first)
        return TrackPhase::repairing; // in all stages, because a version plays (K7)
    if (const auto& change = state.modelChange ? state.modelChange : state.change) {
        switch (change->stage) {
        case Change::Stage::read:
            return TrackPhase::reading;
        case Change::Stage::write:
            return change->model->isRepair ? TrackPhase::repairing : TrackPhase::writing;
        case Change::Stage::check:
            return TrackPhase::checking;
        case Change::Stage::load:
        case Change::Stage::wait:
            return TrackPhase::loading;
        }
    }
    if (state.reload != 0)
        return TrackPhase::loading;
    if (track.versions.empty())
        return TrackPhase::empty;
    if (canPlay(track))
        return state.instrument && !state.stopped ? TrackPhase::ready : TrackPhase::unavailable;
    const bool hasVersion = latestVersionOf(track, session.backendId) >= 0;
    return hasVersion && track.current() == nullptr ? TrackPhase::empty : TrackPhase::needsGeneration;
}

TrackStatus SessionController::Impl::status(const Track& track) const {
    TrackStatus result = workStatus(track);
    result.explainedVersion = explanations.explainedVersion(track.id);
    result.isExplaining = result.explainedVersion != 0;
    result.explanationProblem = explanations.problem(track);
    return result;
}

/// Without the explanation.
TrackStatus SessionController::Impl::workStatus(const Track& track) const {
    const TrackState& state = states.at(track.id);
    const TrackPhase now = phase(track, state);
    if (!backendProblem.empty())
        return {now, backendProblem, true};
    if (now == TrackPhase::ready && !state.failed) {
        std::string text = state.message;
        append(text, !state.loadProblem.empty() ? state.loadProblem : describeHighLoad());
        return {now, std::move(text), false};
    }
    if (!state.message.empty())
        return {now, state.message, state.failed};
    if (now == TrackPhase::needsGeneration)
        return {now,
                "This track needs a version for the backend " + backend->info().name +
                    ". Its other versions stay in the list.",
                false};
    return {now, state.soundProblem, !state.soundProblem.empty()};
}

std::string SessionController::Impl::whatContinues(const Track& track) const {
    const TrackState& state = states.at(track.id);
    if ((state.instrument && !state.stopped) || state.reload != 0)
        return versionName(*track.current()) + " continues.";
    return std::string(track.current() == nullptr ? "The track stays empty." : kNoSound);
}

/// The track plays again. The message of an earlier change stays, but its end from whatContinues() is not
/// correct any more.
void SessionController::Impl::correctNoSoundMessage(const Track& track) {
    std::string& message = states[track.id].message;
    if (!message.ends_with(kNoSound))
        return;
    message.resize(message.size() - kNoSound.size());
    message += whatContinues(track);
}

void SessionController::Impl::tell(const Track& track, std::string message, bool failed) {
    TrackState& state = states[track.id];
    state.message = std::move(message);
    state.failed = failed;
    touch();
}

/// Replaces the message of the last change, because the problem is newer.
void SessionController::Impl::tellSoundProblem(const Track& track, std::string problem) {
    TrackState& state = states[track.id];
    clearMessages(state);
    state.soundProblem = std::move(problem);
    touch();
}

// --- public interface: session ---

SessionController::SessionController(BackendRegistry& registry, Engine& engine, Engine::Clock clock)
    : impl_(std::make_unique<Impl>(*this, registry, engine, clock)) {}
SessionController::~SessionController() = default;

const Session& SessionController::session() const noexcept {
    return impl_->session;
}
std::uint64_t SessionController::revision() const noexcept {
    return impl_->revision;
}
std::uint64_t SessionController::sessionNumber() const noexcept {
    return impl_->sessionNumber;
}

bool SessionController::hasPendingChange() const noexcept {
    return std::any_of(impl_->states.begin(), impl_->states.end(),
                       [](const auto& entry) { return entry.second.change || entry.second.modelChange; });
}
std::uint64_t SessionController::versionChanges() const noexcept {
    return impl_->versionChanges;
}

TrackStatus SessionController::status(std::uint64_t trackId) const {
    const Track* track = impl_->session.find(trackId);
    return track != nullptr ? impl_->status(*track) : TrackStatus{};
}

void SessionController::setPlugin(bool isPlugin) {
    impl_->isPlugin = isPlugin;
}

void SessionController::newSession() {
    impl_->open(makeNewSession(impl_->usableBackendId()));
}
void SessionController::loadExampleSession() {
    impl_->open(impl_->makeExampleSession());
}
void SessionController::replaceSession(Session session) {
    impl_->open(std::move(session));
}

void SessionController::setTempo(double tempo) {
    if (std::isfinite(tempo) && assign(impl_->session.tempo, std::clamp(tempo, kMinTempo, kMaxTempo)))
        impl_->touch();
}

void SessionController::setScale(Scale scale) {
    scale.root = ((scale.root % 12) + 12) % 12;
    if (!assign(impl_->session.scale, scale))
        return;
    impl_->sendAllPatterns();
    impl_->touch();
}

void SessionController::setBars(int bars) {
    const bool usable = std::find(kBarChoices.begin(), kBarChoices.end(), bars) != kBarChoices.end();
    if (!usable || bars == impl_->session.bars)
        return;
    impl_->history.add(OtherBars{impl_->session.bars});
    impl_->changeBars(bars);
}

void SessionController::setBackend(const std::string& id) {
    if (!id.empty() && id != impl_->session.backendId)
        impl_->changeBackend(id);
}

// --- public interface: tracks ---

std::optional<std::uint64_t> SessionController::addTrack() {
    Session& session = impl_->session;
    if (session.freeSlot() < 0)
        return std::nullopt;
    Track track;
    track.id = session.nextTrackId++;
    track.slot = session.freeSlot();
    return impl_->addTrack(std::move(track), session.tracks.size());
}

std::optional<std::uint64_t> SessionController::duplicateTrack(std::uint64_t id) {
    Session& session = impl_->session;
    const Track* source = session.find(id);
    if (source == nullptr || session.freeSlot() < 0)
        return std::nullopt;
    Track copy = *source;
    copy.id = session.nextTrackId++;
    copy.slot = session.freeSlot();
    TrackState& state = impl_->states[copy.id];
    state.loads = impl_->states[id].loads;
    state.audio = impl_->states[id].audio;
    if (state.audio)
        state.audio->job = 0; // the result goes only to the first track
    return impl_->addTrack(std::move(copy), impl_->indexOf(id) + 1);
}

void SessionController::removeTrack(std::uint64_t id) {
    if (impl_->session.find(id) != nullptr)
        impl_->history.add(impl_->takeOut(impl_->indexOf(id)));
}

bool SessionController::canUndoRemove() const {
    return impl_->history.hasRemovedTrack() && impl_->session.freeSlot() >= 0;
}

void SessionController::undoRemove() {
    if (canUndoRemove())
        impl_->putBack(*impl_->history.takeRemovedTrack());
}

void SessionController::moveTrack(std::uint64_t id, int newIndex) {
    auto& tracks = impl_->session.tracks;
    if (impl_->session.find(id) == nullptr)
        return;
    const auto from = static_cast<std::ptrdiff_t>(impl_->indexOf(id));
    const auto to = std::clamp<std::ptrdiff_t>(newIndex, 0, static_cast<std::ptrdiff_t>(tracks.size()) - 1);
    if (from == to)
        return;
    const auto first = tracks.begin();
    if (from < to)
        std::rotate(first + from, first + from + 1, first + to + 1);
    else
        std::rotate(first + to, first + from, first + from + 1);
    impl_->touch();
}

void SessionController::setPrompt(std::uint64_t id, std::string prompt) {
    if (Track* track = impl_->session.find(id); track != nullptr && assign(track->prompt, std::move(prompt)))
        impl_->touch();
}

/// Not an edit of the version: a repaired part (K7) must still replace the first part.
void SessionController::setMatchHarmony(std::uint64_t id, bool matches) {
    if (Track* track = impl_->session.find(id); track != nullptr && assign(track->matchHarmony, matches))
        impl_->touch();
}

/// Not an edit of the version, as setMatchHarmony().
void SessionController::setAdapt(std::uint64_t id, bool adapts) {
    if (Track* track = impl_->session.find(id);
        track != nullptr && assign(track->adapt, std::optional(adapts)))
        impl_->touch();
}

void SessionController::setKeepComposition(std::uint64_t id, bool keeps) {
    if (Track* track = impl_->session.find(id); track != nullptr && assign(track->keepComposition, keeps))
        impl_->touch();
}

void SessionController::toggleStep(std::uint64_t id, int step) {
    const Track* track = impl_->session.find(id);
    const TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr)
        return;
    editPattern({id, version->number}, 0, [step](PatternData& data, const Scale&) {
        return setStepMuted(data, step, !isMuted(data, step));
    });
}

PatternResult SessionController::editPattern(PatternTarget target, std::uint64_t gesture,
                                             const PatternAction& action) {
    Track* track = impl_->session.find(target.trackId);
    const TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || version->number != target.version)
        return {};
    PatternData before = patternOf(*version);
    PatternData after = before;
    PatternResult result = action(after, impl_->session.scale);
    if (hasValueWithoutKnob(after.stepSettings, version->part.knobs))
        return {};
    result.changed = result.changed && after != before;
    if (!result.changed)
        return result;
    // A new scale is also a change: the same numbers then have a different pitch.
    if (!before.modelNotes && (after.notes != before.notes || after.scale != before.scale))
        after.modelNotes = NoteSet{before.notes, before.scale, before.bars, before.steps};
    impl_->remember({target.trackId, target.version, std::move(before)}, after, gesture);
    impl_->changePattern(*track, std::move(after));
    return result;
}

// --- public interface: history ---

bool SessionController::canUndo() const {
    return impl_->history.canUndo([&](const auto& entry) { return impl_->isUsable(entry); });
}

bool SessionController::canRedo() const {
    return impl_->history.canRedo([&](const auto& entry) { return impl_->isUsable(entry); });
}

std::optional<std::uint64_t> SessionController::undo() {
    auto entry = impl_->history.takeUndo([&](const auto& e) { return impl_->isUsable(e); });
    if (!entry)
        return std::nullopt;
    auto [back, trackId] = impl_->use(std::move(*entry));
    impl_->history.addForRedo(std::move(back));
    return trackId;
}

std::optional<std::uint64_t> SessionController::redo() {
    auto entry = impl_->history.takeRedo([&](const auto& e) { return impl_->isUsable(e); });
    if (!entry)
        return std::nullopt;
    auto [back, trackId] = impl_->use(std::move(*entry));
    impl_->history.addForUndo(std::move(back));
    return trackId;
}

// --- public interface: mix and knobs ---

void SessionController::setVolume(std::uint64_t id, double volume) {
    Track* track = impl_->session.find(id);
    if (track == nullptr || !assignPosition(track->volume, volume, 0.0, 1.0))
        return;
    impl_->engine.setVolume(track->slot, static_cast<float>(track->volume));
    impl_->touch();
}

void SessionController::setPan(std::uint64_t id, double pan) {
    Track* track = impl_->session.find(id);
    if (track == nullptr || !assignPosition(track->pan, pan, -1.0, 1.0))
        return;
    impl_->engine.setPan(track->slot, static_cast<float>(track->pan));
    impl_->touch();
}

void SessionController::setMute(std::uint64_t id, bool mute) {
    Track* track = impl_->session.find(id);
    if (track == nullptr || !assign(track->mute, mute))
        return;
    impl_->engine.setMute(track->slot, mute);
    impl_->touch();
}

void SessionController::setSolo(std::uint64_t id, bool solo) {
    Track* track = impl_->session.find(id);
    if (track == nullptr || !assign(track->solo, solo))
        return;
    impl_->engine.setSolo(track->slot, solo);
    impl_->touch();
}

void SessionController::setKnobPosition(std::uint64_t id, int knob, double position, bool byUser) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || !hasKnob(version->part, knob) || !std::isfinite(position))
        return;
    Knob& target = version->part.knobs[static_cast<std::size_t>(knob)];
    double current = target.toNormalised(target.value);
    const bool moved =
        assignPosition(current, position, 0.0, 1.0) && assign(target.value, target.fromNormalised(current));
    if (moved)
        impl_->engine.setKnob(track->slot, knob, static_cast<float>(current));
    const bool newLock = byUser && assign(target.locked, true);
    if (byUser && (moved || newLock))
        impl_->countEdit(*track, moved);
    if (moved || newLock)
        impl_->touch();
}

/// The lock does not change: the starting value is not a value that the user chose.
void SessionController::resetKnob(std::uint64_t id, int knob) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || !hasKnob(version->part, knob))
        return;
    Knob& target = version->part.knobs[static_cast<std::size_t>(knob)];
    if (!assign(target.value, target.def))
        return;
    const double position = target.toNormalised(target.value);
    impl_->engine.setKnob(track->slot, knob, static_cast<float>(position));
    impl_->countEdit(*track);
    impl_->touch();
    impl_->report(track->slot, knobParam(knob), position);
}

void SessionController::setKnobLocked(std::uint64_t id, int knob, bool locked) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || !hasKnob(version->part, knob) ||
        !assign(version->part.knobs[static_cast<std::size_t>(knob)].locked, locked))
        return;
    impl_->countEdit(*track, false);
    impl_->touch();
}

// --- public interface: generation ---

void SessionController::setProvider(std::shared_ptr<ModelProvider> provider, std::string model) {
    impl_->provider = std::move(provider);
    impl_->model = std::move(model);
    if (impl_->provider == nullptr)
        impl_->stopModelWork();
}

void SessionController::setRequestLog(std::shared_ptr<RequestLog> log) {
    impl_->requests.setLog(std::move(log));
}

/// The text for the user, or an empty text.
std::string SessionController::Impl::reasonNotToGenerate(const Track& track) const {
    if (provider == nullptr)
        return std::string(kNoProvider);
    const auto& audio = states.at(track.id).audio;
    if (audio && audio->needsMeasure)
        return "GrooveLM still measures the audio file. Try again in a moment.";
    if (audio && !audio->clip)
        return audio->problem;
    if (audio || !isBlank(track.prompt))
        return {};
    return isAdaptOn(session, track) ? "The prompt is empty. Describe the change, then adapt the track."
                                     : "The prompt is empty. Describe the track, then generate it.";
}

void SessionController::generate(std::uint64_t id, bool sendsAudio) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->backendProblem.empty())
        return;
    if (std::string reason = impl_->reasonNotToGenerate(*track); !reason.empty()) {
        impl_->stop(impl_->states[id].modelChange);
        impl_->tell(*track, std::move(reason), true);
        return;
    }
    Change change;
    Generation& generation = change.model.emplace();
    generation.provider = impl_->provider;
    generation.model = impl_->model;
    generation.deadline = impl_->requestDeadline();
    const bool isEmpty = isBlank(track->prompt); // only with an audio clip
    if (!isEmpty)
        generation.userPrompt = generation.prompt = track->prompt;
    if (const auto& audio = impl_->states[id].audio)
        generation.audio = {audio->values, audio->mode, sendsAudio ? audio->clip : nullptr};
    if (isAdaptOn(impl_->session, *track))
        generation.adaptation.emplace().keepsComposition = track->keepComposition;
    change.keepsLocks = true;
    change.lockVersion = track->current() != nullptr ? track->current()->number : 0;
    if (isEmpty || !impl_->needsNameCheck(*track)) {
        impl_->startWriting(*track, std::move(change));
        return;
    }
    change.stage = Change::Stage::read;
    impl_->startChange(*track, std::move(change));
}

int SessionController::waitingForModel() const noexcept {
    return static_cast<int>(std::count_if(impl_->states.begin(), impl_->states.end(), [&](const auto& entry) {
        const auto& change = entry.second.modelChange;
        return (change && change->stage <= Change::Stage::write) ||
               impl_->explanations.explainedVersion(entry.first) != 0;
    }));
}

// --- public interface: the explanation (F12) ---

std::string SessionController::modulesLine(std::uint64_t id) const {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->canPlay(*track))
        return {};
    const Backend& backend = *impl_->backend;
    return describeModules(backend.modules(track->current()->part.code), backend.info().name);
}

void SessionController::explain(std::uint64_t id) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->canPlay(*track))
        return;
    if (impl_->provider == nullptr)
        impl_->explanations.fail(*track, std::string(kNoProvider));
    else
        impl_->explanations.start(
            impl_->session, *track, *impl_->backend,
            {++impl_->lastGeneration, impl_->provider, impl_->model, impl_->requestDeadline()});
    impl_->touch();
}

void SessionController::cancelExplanation(std::uint64_t id) {
    if (impl_->explanations.cancel(id))
        impl_->touch();
}

// --- public interface: the audio file (F5) ---

/// Null if the track has no file.
TrackAudio* SessionController::Impl::findAudio(std::uint64_t trackId) {
    const auto state = states.find(trackId);
    return state != states.end() && state->second.audio ? &*state->second.audio : nullptr;
}

const TrackAudio* SessionController::audio(std::uint64_t id) const {
    return impl_->findAudio(id);
}

std::uint64_t SessionController::startAudio(std::uint64_t id, AudioSource source, bool isNewFile) {
    static std::atomic<std::uint64_t> lastJob{0};
    if (impl_->session.find(id) == nullptr)
        return 0;
    std::optional<TrackAudio>& audio = impl_->states[id].audio;
    if (!audio)
        audio.emplace();
    // The user can move the start before the first measurement of a new file ends.
    const auto& before = audio->pending;
    const bool isStillNew = before && before->isNewFile && before->source.path == source.path;
    audio->pending = TrackAudio::Pending{std::move(source), isNewFile || isStillNew};
    audio->needsMeasure = true;
    audio->problem.clear();
    audio->job = ++lastJob;
    impl_->touch();
    return audio->job;
}

void SessionController::finishAudio(std::uint64_t id, std::uint64_t job, AudioResult result) {
    TrackAudio* audio = impl_->findAudio(id);
    if (audio == nullptr || job == 0 || audio->job != job)
        return;
    const TrackAudio::Pending pending = std::move(*std::exchange(audio->pending, std::nullopt));
    audio->job = 0;
    audio->needsMeasure = false;
    audio->problem = std::move(result.error);
    if (result.clip == nullptr && audio->problem.empty())
        audio->problem = "GrooveLM cannot read this file.";
    const bool isGood = audio->problem.empty();
    // Without a clip from before, there is nothing to keep, and the interface needs the name of the file.
    if (isGood || audio->clip == nullptr || (result.isSilent && pending.isNewFile)) {
        audio->source = result.source.path.empty() ? pending.source : std::move(result.source);
        audio->clip = isGood ? std::move(result.clip) : nullptr;
        audio->values = isGood ? std::move(result.values) : ClipMeasurements{};
        if (pending.isNewFile)
            audio->isUploadRefused = false;
    }
    impl_->touch();
}

void SessionController::setAudioMode(std::uint64_t id, AudioMode mode) {
    if (TrackAudio* audio = impl_->findAudio(id); audio != nullptr && assign(audio->mode, mode))
        impl_->touch();
}

void SessionController::refuseAudioUpload(std::uint64_t id) {
    if (TrackAudio* audio = impl_->findAudio(id); audio != nullptr && assign(audio->isUploadRefused, true))
        impl_->touch();
}

void SessionController::removeAudio(std::uint64_t id) {
    if (impl_->findAudio(id) == nullptr)
        return;
    impl_->states[id].audio.reset();
    impl_->touch();
}

// --- public interface: parts and versions ---

void SessionController::importPart(std::uint64_t id, std::string json, VersionOrigin origin) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->backendProblem.empty())
        return; // status() already has the problem of the backend

    Change change;
    change.version.prompt = track->prompt;
    change.version.origin = origin;
    change.keepsLocks = true;
    change.lockVersion = track->current() != nullptr ? track->current()->number : 0;
    std::string error;
    const PartImportOptions format{newPartBars(impl_->session), impl_->session.scale, std::nullopt};
    if (!impl_->readPart(*track, change, json, format, error)) {
        impl_->fail(*track, change, "GrooveLM cannot use the new part. Reason: " + error);
        return;
    }
    change.stage = Change::Stage::check;
    impl_->startChange(*track, std::move(change));
}

/// Goes directly to the load: an example is a tested part of the backend and has its gain (B3).
void SessionController::loadExample(std::uint64_t id, int exampleIndex) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->backendProblem.empty())
        return;
    auto examples = impl_->backend->examples();
    if (exampleIndex < 0 || exampleIndex >= static_cast<int>(examples.size()))
        return;
    Change change;
    change.isNew = true;
    change.version = std::move(examples[static_cast<std::size_t>(exampleIndex)]);
    change.version.backendId = impl_->session.backendId;
    change.newPrompt = change.version.prompt;
    impl_->startChange(*track, std::move(change));
}

void SessionController::loadPreset(std::uint64_t id, Preset preset) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->backendProblem.empty() || (!preset.patch && !preset.composition))
        return;
    // The menu prevents both cases, but the session can change while the menu is open.
    std::string problem;
    if (preset.patch && preset.patch->backendId != impl_->session.backendId)
        problem = "The patch needs the backend \"" + preset.patch->backendId + "\".";
    else if (!preset.patch && !impl_->canPlay(*track))
        problem = "The track has no sound. Load a patch first.";
    Change change;
    if (!problem.empty()) {
        impl_->fail(*track, change, "GrooveLM cannot load the preset. Reason: " + problem);
        return;
    }
    const TrackVersion* source = track->current();
    JoinResult joined = joinPreset(preset, source, impl_->session.scale);
    change.isNew = true;
    change.version = std::move(joined.version);
    change.importNote = std::move(joined.note);
    if (preset.patch && !preset.patch->prompt.empty())
        change.newPrompt = preset.patch->prompt;
    if (source != nullptr && !(preset.patch && preset.composition))
        change.sourceVersion = source->number;
    change.preset = std::move(preset);
    change.stage = Change::Stage::check;
    impl_->startChange(*track, std::move(change));
}

/// Does not stop the load of the current version, because that is the version which must continue (G10).
void SessionController::cancelWork(std::uint64_t id) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr)
        return;
    TrackState& state = impl_->states[id];
    if (!state.change && !state.modelChange)
        return;
    impl_->stopChanges(state);
    impl_->tell(*track, "Cancelled. " + impl_->whatContinues(*track), false);
}

void SessionController::selectVersion(std::uint64_t id, int versionIndex) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || versionIndex < 0 || versionIndex >= static_cast<int>(track->versions.size()) ||
        !impl_->backendProblem.empty())
        return;
    const TrackVersion& version = track->versions[static_cast<std::size_t>(versionIndex)];
    if (version.backendId != impl_->session.backendId) {
        impl_->tell(*track,
                    versionName(version) + " needs the backend \"" + version.backendId + "\". " +
                        impl_->whatContinues(*track),
                    true);
        return;
    }
    TrackState& state = impl_->states[id];
    if (versionIndex != track->currentVersion) {
        Change change;
        change.version = version;
        change.load = impl_->knownLoad(*track, version.number);
        impl_->startChange(*track, std::move(change));
        return;
    }
    const bool plays = state.instrument && !state.stopped;
    if (state.change) {
        impl_->stop(state.change);
        impl_->tell(*track, impl_->workNote(*track), false);
    }
    if (!plays && state.reload == 0) {
        Impl::clearMessages(state);
        impl_->startReload(*track);
        impl_->touch();
    }
}

// --- public interface: lifecycle ---

void SessionController::prepare(const PlaybackSettings& settings) {
    // A check that is ready becomes a load, and then it is part of the work below. A check that still runs
    // continues; its load uses the new settings later.
    impl_->applyResults();
    impl_->settings = settings;

    // Engine::prepare keeps the programs. An instrument for the old settings would ring out at the start of
    // the next playback, and a bounce would not be the same each time (H3). One silent block moves the old
    // instruments to the tails, and Engine::prepare drops the tails. This is safe because audio is stopped.
    for (int slot = 0; slot < kMaxTracks; ++slot)
        impl_->engine.clearProgram(slot);
    impl_->engine.process({}, {}, 1);
    impl_->engine.prepare(settings.sampleRate, settings.maxBlockSize);

    // The loads do not go through the queue, so a long check cannot delay them. Loads that are in the queue
    // have the old settings. They start again here.
    std::vector<Job> jobs;
    for (const Track& track : impl_->session.tracks) {
        TrackState& state = impl_->states[track.id];
        impl_->stopReload(state);
        impl_->stopMeasurement(state);
        const auto failed = state.failedLoads.find(settings.sampleRate);
        if (failed != state.failedLoads.end()) {
            // The track has no sound. It can have an instrument for the sample rate before.
            if (std::exchange(state.instrument, nullptr) != nullptr || state.soundProblem != failed->second)
                impl_->tellSoundProblem(track, failed->second);
            state.stopped = false;
        } else if (impl_->canPlay(track)) {
            jobs.push_back(impl_->makeReload(track));
            state.reload = jobs.back().generation;
        }
        for (std::optional<Change>* change : {&state.change, &state.modelChange}) {
            if (!*change || (*change)->stage < Change::Stage::load)
                continue;
            impl_->worker.cancel((*change)->generation);
            (*change)->stage = Change::Stage::load; // an instrument that waits has the old settings
            (*change)->loaded.reset();
            jobs.push_back(impl_->makeChangeLoad(track, **change));
            (*change)->generation = jobs.back().generation;
        }
    }
    for (JobResult& result : runInParallel(jobs))
        impl_->apply(std::move(result));
    impl_->playRepairedParts(); // at once, because the transport stands: not in the middle of a bounce (H3)
    impl_->engine.collectGarbage();
}

void SessionController::update() {
    impl_->applyResults();
    impl_->playRepairedParts();
    impl_->stopLateRequests();
    impl_->findStoppedInstruments();
    impl_->startMeasurements();
    impl_->engine.collectGarbage();
}

bool SessionController::isBusy() const {
    return impl_->worker.isBusy();
}

void SessionController::waitUntilIdle() {
    do {
        impl_->worker.waitUntilIdle();
        update();
    } while (isBusy());
}

} // namespace octet
