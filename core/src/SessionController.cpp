#include "octet/core/SessionController.h"
#include "controller_versions.h"
#include "controller_worker.h"
#include <algorithm>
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

Param knobParam(int knob) {
    return static_cast<Param>(static_cast<int>(Param::knob1) + knob);
}

bool isKnob(int knob) {
    return knob >= 0 && knob < kKnobCount;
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

/// K7: a knob that does nothing does not stop the part, but the user must know it.
std::string describeSilentKnobs(const Part& part, const std::array<bool, kKnobCount>& audible) {
    std::string text;
    for (std::size_t i = 0; i < audible.size(); ++i)
        if (!audible[i])
            append(text, "Knob " + std::to_string(i + 1) + " (" + part.knobs[i].label +
                             ") does not change the sound.");
    return text;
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
    double load = 0.0; // processor time divided by audio time
};

/// A version on its way to become the current one. The session does not change before the instrument is
/// loaded.
struct Change {
    enum class Stage { check, load };

    Stage stage = Stage::load;
    std::uint64_t generation = 0; // of its job
    TrackVersion version;
    bool isNew = false;                         // false: a version from the list
    std::optional<std::string> newPrompt;       // goes to the track together with the version
    bool keepsLocks = false;                    // K4 is for new parts, not for examples and old versions
    std::array<bool, kKnobCount> lockedKnobs{}; // they came from the current version (K4)
    std::optional<KnownLoad> load;
    std::string importNote; // for the user, after the change: from the text of the part
    std::string checkNote;  // the same, from the check
};

/// Everything about a track that is not in the session file.
struct TrackState {
    std::shared_ptr<Instrument> instrument; // what plays; null: no sound
    bool stopped = false;     // the instrument gives silence: a runtime error or the overload protection
    std::uint64_t reload = 0; // generation of the job that loads the current version, or 0
    std::optional<Change> change;
    std::string soundProblem;       // why the current version has no sound, or empty
    std::string message;            // about the last change; more important than soundProblem
    bool failed = false;            // is `message` about a failure?
    std::map<int, KnownLoad> loads; // by version number
    /// The problem for each sample rate at which the current version did not load. The same load gives the
    /// same error, and it can cost memory each time. Only the user starts it again.
    std::map<double, std::string> failedLoads;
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
    case TrackPhase::checking:
        return "checking";
    case TrackPhase::needsGeneration:
        return "needs generation";
    case TrackPhase::unavailable:
        return "unavailable";
    }
    return "empty";
}

struct SessionController::Impl {
    Impl(SessionController& controller, BackendRegistry& backends, Engine& audioEngine)
        : owner(controller), registry(backends), engine(audioEngine) {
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
    void removeTrack(std::size_t index);
    void undoRemove();
    std::size_t indexOf(std::uint64_t id) const;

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

    // --- jobs ---
    Job makeJob(Job::Kind, const Track&, const Part&);
    std::uint64_t submit(Job job) {
        const auto generation = job.generation;
        worker.submit(std::move(job));
        return generation;
    }
    void stopReload(TrackState&);
    void stopChange(TrackState&);
    void startReload(const Track&);
    Job makeReload(const Track&);
    Job makeChangeLoad(const Track&, const Change&);
    bool mustMeasure(const std::optional<KnownLoad>&) const;
    std::optional<KnownLoad> knownLoad(const Track&, int versionNumber) const;
    void startChange(const Track&, Change);
    void applyResults();
    void apply(JobResult);
    void finishReload(const Track&, JobResult);
    bool addNewLocks(const Track&, Change&) const;
    void finishCheck(const Track&, const JobResult&);
    void finishChange(Track&, JobResult);
    void switchVersion(Track&, Change, std::unique_ptr<Instrument>);
    void findStoppedInstruments();
    std::string describeHighLoad() const;

    // --- status ---
    TrackStatus status(const Track&) const;
    TrackPhase phase(const Track&, const TrackState&) const;
    std::string whatContinues(const Track&) const;
    void tell(const Track&, std::string message, bool failed);
    void tellSoundProblem(const Track&, std::string problem);
    static void clearMessages(TrackState& state) {
        state.soundProblem.clear();
        state.message.clear();
        state.failed = false;
    }

    struct Removed {
        Track track;
        std::size_t index = 0;
        std::string backendId; // of the session at that time
        TrackState state;
    };

    SessionController& owner;
    BackendRegistry& registry;
    Engine& engine;
    Session session;
    std::map<std::uint64_t, TrackState> states;
    std::vector<Removed> removed; // the last one comes back first
    Backend* backend = nullptr;
    std::string backendProblem; // why the session backend cannot play, or empty (S5, B10)
    PlaybackSettings settings;
    std::uint64_t revision = 0;
    std::uint64_t versionChanges = 0;
    std::uint64_t lastGeneration = 0;
    Worker worker;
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
        stopChange(state);
        stopReload(state);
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
    removed.clear();
    session = std::move(next);
    repair(session);
    findBackend();
    for (Track& track : session.tracks)
        openTrack(track);
    touch();
}

void SessionController::Impl::close(Track& track) {
    TrackState& state = states[track.id];
    stopChange(state);
    stopReload(state);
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

void SessionController::Impl::removeTrack(std::size_t index) {
    Track& track = session.tracks[index];
    close(track);
    clearMix(track.slot, track.solo);
    const auto state = states.find(track.id);
    removed.push_back({std::move(track), index, session.backendId, std::move(state->second)});
    states.erase(state);
    session.tracks.erase(session.tracks.begin() + static_cast<std::ptrdiff_t>(index));
    if (removed.size() > static_cast<std::size_t>(kMaxTracks))
        removed.erase(removed.begin());
    touch();
}

void SessionController::Impl::undoRemove() {
    Removed last = std::move(removed.back());
    removed.pop_back();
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
    addTrack(std::move(track), index);
}

std::size_t SessionController::Impl::indexOf(std::uint64_t id) const {
    const auto found = std::find_if(session.tracks.begin(), session.tracks.end(),
                                    [&](const Track& t) { return t.id == id; });
    return static_cast<std::size_t>(found - session.tracks.begin());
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
    std::array<double, kKnobCount> positions{0.5, 0.5, 0.5, 0.5};
    if (const TrackVersion* version = track.current())
        for (std::size_t i = 0; i < positions.size(); ++i)
            positions[i] = version->part.knobs[i].toNormalised(version->part.knobs[i].value);
    for (int i = 0; i < kKnobCount; ++i) {
        const double position = positions[static_cast<std::size_t>(i)];
        engine.setKnob(track.slot, i, static_cast<float>(position));
        report(track.slot, knobParam(i), position);
    }
}

Engine::Program SessionController::Impl::makeProgram(const Track& track, const TrackState& state) const {
    const Part& part = track.current()->part;
    return {state.instrument, buildPattern(part, session.scale, session.bars), part.gain, part.knobs, {}};
}

/// The instrument stays: scale, loop length and muted steps change only the notes.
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

void SessionController::Impl::stopChange(TrackState& state) {
    if (state.change)
        worker.cancel(state.change->generation);
    state.change.reset();
}

/// A part that comes from a file or from the examples did not pass a check here. Its load must be measured,
/// or one track can stop the audio of the host.
bool SessionController::Impl::mustMeasure(const std::optional<KnownLoad>& load) const {
    return !load || load->sampleRate != settings.sampleRate;
}

std::optional<KnownLoad> SessionController::Impl::knownLoad(const Track& track, int versionNumber) const {
    const auto& loads = states.at(track.id).loads;
    const auto found = loads.find(versionNumber);
    return found != loads.end() ? std::optional(found->second) : std::nullopt;
}

Job SessionController::Impl::makeReload(const Track& track) {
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

/// A reload of the current version continues, because the change can fail.
void SessionController::Impl::startChange(const Track& track, Change change) {
    TrackState& state = states[track.id];
    stopChange(state);
    change.generation =
        submit(change.stage == Change::Stage::check ? makeJob(Job::Kind::check, track, change.version.part)
                                                    : makeChangeLoad(track, change));
    state.change = std::move(change);
    state.message.clear();
    state.failed = false;
    touch();
}

void SessionController::Impl::applyResults() {
    for (JobResult& result : worker.takeResults())
        apply(std::move(result));
}

/// A result is out of date if no track waits for its generation. Its instrument is then unloaded here.
void SessionController::Impl::apply(JobResult result) {
    Track* track = session.find(result.trackId);
    if (track == nullptr)
        return;
    const TrackState& state = states[track->id];
    if (result.load.instrument && result.load.cpuLoad > kMaxPartLoad) {
        result.load.instrument.reset();
        result.load.error = "The part needs " + percent(result.load.cpuLoad) +
                            " of the processor time that is available. Use fewer notes or simpler code.";
    } else if (result.load.instrument &&
               result.load.peakLoad > std::max(kMaxPartLoad, kPeakOfAverage * result.load.cpuLoad)) {
        result.load.instrument.reset();
        result.load.error = "The part needs too much processor time in some short moments. The audio would "
                            "have a break each time. Use fewer notes or simpler code.";
    }
    if (state.reload == result.generation)
        finishReload(*track, std::move(result));
    else if (!state.change || state.change->generation != result.generation)
        return;
    else if (state.change->stage == Change::Stage::check)
        finishCheck(*track, result);
    else
        finishChange(*track, std::move(result));
}

void SessionController::Impl::finishReload(const Track& track, JobResult result) {
    TrackState& state = states[track.id];
    const int number = track.current()->number;
    const std::string loadMessage = describeHighLoad();
    state.reload = 0;
    const bool wasPlaying = state.instrument != nullptr && !state.stopped;
    state.instrument = std::move(result.load.instrument);
    state.stopped = false;
    state.soundProblem.clear();
    if (state.instrument) {
        if (result.settings.measureLoad)
            state.loads[number] = {result.settings.sampleRate, result.load.cpuLoad};
        engine.setProgram(track.slot, makeProgram(track, state));
        if (!wasPlaying || describeHighLoad() != loadMessage)
            touch();
        return;
    }
    engine.clearProgram(track.slot);
    std::string problem = versionName(*track.current()) +
                          " did not load. Reason: " + asSentence(result.load.error) +
                          " The track has no sound. Select the version to try again.";
    state.failedLoads[result.settings.sampleRate] = problem;
    tellSoundProblem(track, std::move(problem));
}

/// K4: a knob that the user locked after the import keeps its meaning, range and value. The new code does not
/// know this knob, so the part needs a new check with it. Returns true if there is such a knob.
///
/// A knob that the user unlocks during the check stays in the new part, because the code was checked with it.
/// The new part has the knob without a lock.
bool SessionController::Impl::addNewLocks(const Track& track, Change& change) const {
    const TrackVersion* current = track.current();
    if (current == nullptr || !change.keepsLocks)
        return false;
    bool found = false;
    for (std::size_t i = 0; i < change.lockedKnobs.size(); ++i) {
        if (change.lockedKnobs[i] || !current->part.knobs[i].locked)
            continue;
        change.lockedKnobs[i] = found = true;
        change.version.part.knobs[i] = current->part.knobs[i];
    }
    return found;
}

void SessionController::Impl::finishCheck(const Track& track, const JobResult& result) {
    TrackState& state = states[track.id];
    Change change = std::move(*state.change);
    state.change.reset();
    if (addNewLocks(track, change)) {
        startChange(track, std::move(change)); // the same stage again
        return;
    }
    if (!result.check.ok) {
        tell(track,
             "The new part did not pass the check. Reason: " + asSentence(result.check.error) + " " +
                 whatContinues(track),
             true);
        return;
    }
    if (std::isfinite(result.check.gain) && result.check.gain > 0.0)
        change.version.part.gain = result.check.gain;
    change.load = {result.settings.sampleRate, result.check.cpuLoad};
    change.checkNote = describeSilentKnobs(change.version.part, result.check.knobAudible);
    change.stage = Change::Stage::load;
    startChange(track, std::move(change));
}

void SessionController::Impl::finishChange(Track& track, JobResult result) {
    TrackState& state = states[track.id];
    Change change = std::move(*state.change);
    state.change.reset();
    if (addNewLocks(track, change)) { // the user locked a knob during the load
        change.stage = Change::Stage::check;
        startChange(track, std::move(change));
        return;
    }
    if (result.load.instrument) {
        if (result.settings.measureLoad)
            change.load = {result.settings.sampleRate, result.load.cpuLoad};
        switchVersion(track, std::move(change), std::move(result.load.instrument));
        return;
    }
    // A new version passed its check, so it stays in the list and the user can try it again (G7).
    if (change.isNew) {
        ++versionChanges;
        const int index = addVersion(track, std::move(change.version));
        change.version = track.versions[static_cast<std::size_t>(index)];
        if (change.load)
            state.loads[change.version.number] = *change.load;
    }
    tell(track,
         versionName(change.version) + " did not load. Reason: " + asSentence(result.load.error) + " " +
             whatContinues(track),
         true);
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
    TrackState& state = states[track.id];
    ++versionChanges;
    stopReload(state);
    if (const TrackVersion* old = track.current()) {
        // The user can move a locked knob during the check. The new version gets the last value (K4).
        for (std::size_t i = 0; i < change.lockedKnobs.size(); ++i)
            if (change.lockedKnobs[i])
                change.version.part.knobs[i] = old->part.knobs[i];
        // The prompt follows the version, but text that the user typed must not get lost.
        if (!change.isNew && track.prompt == old->prompt)
            change.newPrompt = change.version.prompt;
    }
    if (change.newPrompt)
        track.prompt = *change.newPrompt;
    const int number = change.version.number;
    track.currentVersion =
        change.isNew ? addVersion(track, std::move(change.version)) : indexOfVersion(track, number);
    if (change.load)
        state.loads[track.current()->number] = *change.load;
    std::erase_if(state.loads, [&](const auto& entry) { return indexOfVersion(track, entry.first) < 0; });
    state.failedLoads.clear();
    state.instrument = std::move(loaded);
    state.stopped = false;
    state.soundProblem.clear();

    Engine::Program program = makeProgram(track, state);
    engine.clearProgram(track.slot);
    program.knobChange.emplace();
    program.knobChange->from = engine.knobPositions(track.slot);
    sendKnobs(track);
    program.knobChange->to = engine.knobPositions(track.slot);
    engine.setProgram(track.slot, std::move(program));
    append(change.importNote, change.checkNote);
    tell(track, std::move(change.importNote), false);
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

// --- status ---

TrackPhase SessionController::Impl::phase(const Track& track, const TrackState& state) const {
    if (!backendProblem.empty())
        return TrackPhase::unavailable;
    if (state.change)
        return state.change->stage == Change::Stage::check ? TrackPhase::checking : TrackPhase::loading;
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
    const TrackState& state = states.at(track.id);
    const TrackPhase now = phase(track, state);
    if (!backendProblem.empty())
        return {now, backendProblem, true};
    if (now == TrackPhase::ready && !state.failed) {
        std::string text = state.message;
        append(text, describeHighLoad());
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
    return track.current() == nullptr ? "The track stays empty." : "The track still has no sound.";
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

SessionController::SessionController(BackendRegistry& registry, Engine& engine)
    : impl_(std::make_unique<Impl>(*this, registry, engine)) {}
SessionController::~SessionController() = default;

const Session& SessionController::session() const noexcept {
    return impl_->session;
}
std::uint64_t SessionController::revision() const noexcept {
    return impl_->revision;
}

bool SessionController::hasPendingChange() const noexcept {
    return std::any_of(impl_->states.begin(), impl_->states.end(),
                       [](const auto& entry) { return entry.second.change.has_value(); });
}
std::uint64_t SessionController::versionChanges() const noexcept {
    return impl_->versionChanges;
}

TrackStatus SessionController::status(std::uint64_t trackId) const {
    const Track* track = impl_->session.find(trackId);
    return track != nullptr ? impl_->status(*track) : TrackStatus{};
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
    if (!usable || !assign(impl_->session.bars, bars))
        return;
    impl_->sendAllPatterns();
    impl_->touch();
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
    impl_->states[copy.id].loads = impl_->states[id].loads;
    return impl_->addTrack(std::move(copy), impl_->indexOf(id) + 1);
}

void SessionController::removeTrack(std::uint64_t id) {
    if (impl_->session.find(id) != nullptr)
        impl_->removeTrack(impl_->indexOf(id));
}

bool SessionController::canUndoRemove() const {
    return !impl_->removed.empty() && impl_->session.freeSlot() >= 0;
}

void SessionController::undoRemove() {
    if (canUndoRemove())
        impl_->undoRemove();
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

void SessionController::toggleStep(std::uint64_t id, int step) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || step < 0 || step >= version->part.bars * kStepsPerBar)
        return;
    auto& muted = version->part.mutedSteps;
    const auto place = std::lower_bound(muted.begin(), muted.end(), step);
    if (place != muted.end() && *place == step)
        muted.erase(place);
    else
        muted.insert(place, step);
    impl_->sendPattern(*track);
    impl_->touch();
}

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
    if (version == nullptr || !isKnob(knob) || !std::isfinite(position))
        return;
    Knob& target = version->part.knobs[static_cast<std::size_t>(knob)];
    double current = target.toNormalised(target.value);
    const bool moved =
        assignPosition(current, position, 0.0, 1.0) && assign(target.value, target.fromNormalised(current));
    if (moved)
        impl_->engine.setKnob(track->slot, knob, static_cast<float>(current));
    const bool newLock = byUser && assign(target.locked, true);
    if (moved || newLock)
        impl_->touch();
}

/// The lock does not change: the starting value is not a value that the user chose.
void SessionController::resetKnob(std::uint64_t id, int knob) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version == nullptr || !isKnob(knob))
        return;
    Knob& target = version->part.knobs[static_cast<std::size_t>(knob)];
    if (!assign(target.value, target.def))
        return;
    const double position = target.toNormalised(target.value);
    impl_->engine.setKnob(track->slot, knob, static_cast<float>(position));
    impl_->touch();
    impl_->report(track->slot, knobParam(knob), position);
}

void SessionController::setKnobLocked(std::uint64_t id, int knob, bool locked) {
    Track* track = impl_->session.find(id);
    TrackVersion* version = track != nullptr ? track->current() : nullptr;
    if (version != nullptr && isKnob(knob) &&
        assign(version->part.knobs[static_cast<std::size_t>(knob)].locked, locked))
        impl_->touch();
}

// --- public interface: parts and versions ---

void SessionController::importPart(std::uint64_t id, std::string json, VersionOrigin origin) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->backendProblem.empty())
        return; // status() already has the problem of the backend

    Change change;
    change.keepsLocks = true;
    PartImportOptions options{impl_->session.bars, impl_->session.scale, std::nullopt};
    if (const TrackVersion* version = track->current()) {
        options.currentKnobs = version->part.knobs;
        for (std::size_t i = 0; i < change.lockedKnobs.size(); ++i)
            change.lockedKnobs[i] = version->part.knobs[i].locked;
    }
    PartImportResult parsed = parsePart(json, options);
    if (!parsed.part) {
        impl_->tell(*track,
                    "Octet cannot use the new part. Reason: " + asSentence(parsed.error) + " " +
                        impl_->whatContinues(*track),
                    true);
        return;
    }
    change.stage = Change::Stage::check;
    change.isNew = true;
    change.version.prompt = parsed.prompt.empty() ? track->prompt : parsed.prompt;
    if (!parsed.prompt.empty())
        change.newPrompt = parsed.prompt;
    change.version.backendId = impl_->session.backendId;
    change.version.origin = origin;
    change.version.part = std::move(*parsed.part);
    if (parsed.removedNotes > 0)
        change.importNote = std::to_string(parsed.removedNotes) + " of the notes start after bar " +
                            std::to_string(change.version.part.bars) +
                            ", which is the last bar of the part. The part does not have these notes.";
    if (parsed.hasTooManyNotes)
        append(change.importNote, "The text has more than 400 notes. Octet uses only the first 400.");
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

/// Does not stop the load of the current version, because that is the version which must continue (G10).
void SessionController::cancelWork(std::uint64_t id) {
    const Track* track = impl_->session.find(id);
    if (track == nullptr || !impl_->states[id].change)
        return;
    impl_->stopChange(impl_->states[id]);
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
        impl_->stopChange(state);
        impl_->touch();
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
        if (state.change && state.change->stage == Change::Stage::load) {
            impl_->worker.cancel(state.change->generation);
            jobs.push_back(impl_->makeChangeLoad(track, *state.change));
            state.change->generation = jobs.back().generation;
        }
    }
    for (JobResult& result : runInParallel(jobs))
        impl_->apply(std::move(result));
    impl_->engine.collectGarbage();
}

void SessionController::update() {
    impl_->applyResults();
    impl_->findStoppedInstruments();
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
