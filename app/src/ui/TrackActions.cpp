#include "ui/TrackActions.h"
#include "plugin/FactoryPresets.h"
#include "ui/AudioText.h"
#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

namespace octet {
namespace {

int indexOf(const Session& session, std::uint64_t id) {
    for (std::size_t i = 0; i < session.tracks.size(); ++i)
        if (session.tracks[i].id == id)
            return static_cast<int>(i);
    return -1;
}

/// The current version of the track, or null if it is not the one with this number in this session. The timer
/// of the processor changes the version, and the interface sees it only with its next update.
const TrackVersion* findVersion(const SessionController& controller, std::uint64_t sessionNumber,
                                std::uint64_t trackId, int number) {
    const auto* track = controller.session().find(trackId);
    const auto* version = track != nullptr ? track->current() : nullptr;
    const bool isShown =
        controller.sessionNumber() == sessionNumber && version != nullptr && version->number == number;
    return isShown ? version : nullptr;
}

// --- presets (F3) ---

constexpr PresetContent kPresetContents[] = {PresetContent::patchAndComposition, PresetContent::patch,
                                             PresetContent::composition};

PresetContent contentOf(const Preset& preset) {
    if (preset.patch)
        return preset.composition ? PresetContent::patchAndComposition : PresetContent::patch;
    return PresetContent::composition;
}

const char* saveItemText(PresetContent content) {
    switch (content) {
    case PresetContent::patchAndComposition:
        return "Patch and composition...";
    case PresetContent::patch:
        return "Only the patch...";
    case PresetContent::composition:
        return "Only the composition...";
    }
    return "";
}

const char* loadMenuText(PresetContent content) {
    switch (content) {
    case PresetContent::patchAndComposition:
        return "Patch and composition";
    case PresetContent::patch:
        return "Patches";
    case PresetContent::composition:
        return "Compositions";
    }
    return "";
}

juce::String describe(PresetContent content, int trackNumber) {
    const auto track = " of track " + juce::String(trackNumber);
    switch (content) {
    case PresetContent::patchAndComposition:
        return "Patch and composition" + track;
    case PresetContent::patch:
        return "Patch" + track;
    case PresetContent::composition:
        return "Composition" + track + ", without step values";
    }
    return {};
}

/// The check cannot hear notes after the end of the track, so parsePreset() refuses such a composition.
bool canSave(const TrackVersion& version, PresetContent content) {
    return content == PresetContent::patch || countNotes(version.part) > 0;
}

bool hasDrums(const Preset& preset) {
    return (preset.patch && !preset.patch->pitched) || (preset.composition && !preset.composition->pitched);
}

/// After the name of the preset: " (drums)", " (4 knobs)" for an old sound (F7), or " (drums, 4 knobs)".
juce::String presetAddition(const Preset& preset) {
    juce::StringArray words;
    if (hasDrums(preset))
        words.add("drums");
    if (preset.patch && !preset.patch->knobs.hasPages())
        words.add(juce::String(kOldKnobCount) + " knobs");
    return words.isEmpty() ? juce::String() : " (" + words.joinIntoString(", ") + ")";
}

// --- the step sequencer (F6) ---

/// The version that the view shows, or null if the session has a different one in the meantime.
const TrackVersion* findVersion(const SessionController& controller, const SequencerView& view) {
    return findVersion(controller, view.sessionNumber, view.trackId, view.version);
}

/// The data can be newer than the view.
bool isAfterEnd(const PatternData& data, const SequencerView& view, int step) {
    return step >= std::min(data.steps, view.sessionBars * kStepsPerBar);
}

// --- the audio file (F5) ---

/// The formats of AudioFileReader. The content of the file decides, not its name.
constexpr const char* kAudioFiles = "*.wav;*.wave;*.aif;*.aiff;*.aifc;*.flac;*.ogg;*.oga;*.opus;*.mp3;*.m4a;"
                                    "*.aac;*.caf";

void addDisabledItem(juce::PopupMenu& menu, const juce::String& text) {
    menu.addItem(text, false, false, nullptr);
}

} // namespace

/// What the menu of the presets needs to know. The session can change while the menu is open, so the actions
/// examine the track again.
struct TrackActions::PresetTarget {
    std::string backendId;
    bool isBackendReady = false;
    bool hasSound = false;               // of the backend of the session
    std::optional<TrackVersion> version; // that plays now
};

TrackActions::TrackActions(PluginProcessor& processor, juce::Component& owner)
    : processor_(processor), owner_(owner) {
    onShowMenu = [this](juce::PopupMenu& menu, juce::Component& target) {
        menu.setLookAndFeel(&owner_.getLookAndFeel());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target));
    };
    onChooseAudio = [this](std::function<void(const juce::File&)> onFile) {
        // Without a folder, macOS opens the one of the last dialog.
        audioChooser_ = std::make_unique<juce::FileChooser>("Load an audio file", juce::File(), kAudioFiles);
        audioChooser_->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [onFile = std::move(onFile)](const juce::FileChooser& chooser) {
                if (chooser.getResult() != juce::File())
                    onFile(chooser.getResult());
            });
    };
    onNewTitle = [](juce::Component& focused) {
        if (auto* handler = focused.getAccessibilityHandler())
            handler->notifyAccessibilityEvent(juce::AccessibilityEvent::titleChanged);
    };
    onAnnounce = [](const juce::String& text) {
        juce::AccessibilityHandler::postAnnouncement(
            text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    };
}

template <typename Action> void TrackActions::edit(Action&& action) {
    processor_.editSession(std::forward<Action>(action));
}

template <typename Action> void TrackActions::editParameter(Action&& action) {
    processor_.editParameter(std::forward<Action>(action));
}

template <typename Action> void TrackActions::editValue(Action&& action) {
    editParameter([&](SessionController& c) {
        if (c.sessionNumber() == sessionNumber_)
            action(c);
    });
}

template <typename Action> bool TrackActions::editKnob(const TrackView& track, Action&& action) {
    bool isShown = false;
    editParameter([&](SessionController& c) {
        isShown = findVersion(c, track.sessionNumber, track.id, track.version) != nullptr;
        if (isShown)
            action(c);
    });
    return isShown;
}

template <typename Action> void TrackActions::editAudio(Action&& action) {
    processor_.gate().edit([&](SessionController& c) {
        if (c.sessionNumber() == sessionNumber_)
            action(c);
    });
}

template <typename Action>
void TrackActions::editInGesture(const TrackView& track, Param kind, Action&& action) {
    processor_.beginParameterGesture(track.slot, kind);
    editParameter(std::forward<Action>(action));
    processor_.endParameterGesture(track.slot, kind);
}

void TrackActions::connectGesture(ValueControl& control, const TrackView& track, Param kind) {
    connectGesture(control, track, [kind] { return kind; });
}

void TrackActions::connectGesture(ValueControl& control, const TrackView& track,
                                  std::function<Param()> kind) {
    // The view and the knob page can change during a drag. The gesture must end on the parameter on which it
    // started, because that parameter ignores the host until then.
    struct Target {
        int slot = 0;
        Param kind = Param::volume;
    };
    const auto target = std::make_shared<Target>();
    control.onGestureStart = [this, &track, kind = std::move(kind), target] {
        *target = {track.slot, kind()};
        processor_.beginParameterGesture(target->slot, target->kind);
    };
    control.onGestureEnd = [this, target] { processor_.endParameterGesture(target->slot, target->kind); };
}

TrackActions::Param TrackActions::knobParam(int knob) {
    return static_cast<Param>(static_cast<int>(Param::knob1) + knob);
}

void TrackActions::select(std::uint64_t id) {
    if (std::exchange(selected_, id) == id)
        return;
    selectStep(-1);
    if (onSelectionChanged)
        onSelectionChanged();
}

void TrackActions::selectStep(int step) {
    step = std::max(-1, step);
    if (std::exchange(selectedStep_, step) != step && onStepSelected)
        onStepSelected();
}

void TrackActions::keepSelectionValid(const SessionController& controller) {
    const Session& session = controller.session();
    if (std::exchange(sessionNumber_, controller.sessionNumber()) != controller.sessionNumber()) {
        selectStep(-1);
        lastPitches_.clear();
    }
    if (session.find(selected_) == nullptr && !session.tracks.empty())
        select(session.tracks.front().id);
    const auto* track = session.find(selected_);
    const auto* version = track != nullptr ? track->current() : nullptr;
    const int pages = version != nullptr ? std::min(version->part.bars, session.bars) : 0;
    if (selectedStep_ >= pages * kStepsPerBar)
        selectStep(-1);
}

KnobPage TrackActions::knobPage(std::uint64_t id) const {
    const auto found = knobPages_.find(id);
    return found != knobPages_.end() ? found->second : KnobPage::texture;
}

void TrackActions::selectKnobPage(std::uint64_t id, KnobPage page) {
    if (knobPage(id) == page)
        return;
    knobPages_[id] = page;
    if (onKnobPageChanged)
        onKnobPageChanged(id);
}

void TrackActions::addTrack() {
    std::optional<std::uint64_t> added;
    edit([&](SessionController& c) { added = c.addTrack(); });
    if (!added)
        return;
    knobPages_.erase(*added); // a session from before can have used the same id
    select(*added);
}

void TrackActions::duplicate(std::uint64_t id) {
    std::optional<std::uint64_t> added;
    edit([&](SessionController& c) { added = c.duplicateTrack(id); });
    if (!added)
        return processor_.setNotice("GrooveLM cannot duplicate the track. A session has at most 16 tracks.");
    knobPages_[*added] = knobPage(id);
    select(*added);
}

void TrackActions::remove(std::uint64_t id) {
    std::uint64_t next = selected_;
    edit([&](SessionController& c) {
        const int index = indexOf(c.session(), id);
        const auto& tracks = c.session().tracks;
        if (selected_ == id && tracks.size() > 1)
            next = tracks[static_cast<std::size_t>(index > 0 ? index - 1 : 1)].id;
        c.removeTrack(id);
    });
    select(next);
}

void TrackActions::undoRemove() {
    edit([](SessionController& c) { c.undoRemove(); });
}

void TrackActions::moveTo(std::uint64_t id, int index) {
    edit([&](SessionController& c) {
        const int last = static_cast<int>(c.session().tracks.size()) - 1;
        c.moveTrack(id, juce::jlimit(0, std::max(0, last), index));
    });
}

void TrackActions::moveBy(std::uint64_t id, int places) {
    int index = -1;
    edit([&](SessionController& c) {
        index = indexOf(c.session(), id);
        const int target = index + places;
        if (index >= 0 && target >= 0 && target < static_cast<int>(c.session().tracks.size()))
            c.moveTrack(id, target);
    });
}

void TrackActions::toggleStep(const TrackView& track, int step) {
    const auto index = static_cast<std::size_t>(step);
    if (index >= track.steps.size() || track.steps[index].velocity <= 0.0f)
        return;
    edit([&](SessionController& c) { c.toggleStep(track.id, step); });
    forgetStepProblem();
}

// --- the step sequencer (F6) ---

/// The host hears only of an edit that changed something. A click that only selects a step is not an edit.
/// The view can still show the session from before a state of the host, and then the edit does nothing.
bool TrackActions::editVersion(const SequencerView& view, std::uint64_t gesture,
                               const VersionAction& action) {
    PatternResult result;
    editParameter([&](SessionController& c) {
        if (const auto* version = findVersion(c, view))
            result = c.editPattern(view.target(), gesture, [&](PatternData& data, const Scale& scale) {
                return action(data, version->part, scale);
            });
    });
    if (result.changed)
        processor_.markProjectChanged();
    if (!result.problem.empty()) {
        stepProblem_ = juce::String::fromUTF8(result.problem.c_str());
        processor_.setNotice(stepProblem_);
    } else if (result.changed) {
        forgetStepProblem();
    }
    return result.changed;
}

/// Call it after a change of the notes. The problem is then not about the last edit any more. A newer message
/// about something else stays.
void TrackActions::forgetStepProblem() {
    if (stepProblem_.isNotEmpty() && processor_.notice() == stepProblem_)
        processor_.setNotice({});
    stepProblem_.clear();
}

bool TrackActions::editPattern(const SequencerView& view, std::uint64_t gesture,
                               const PatternAction& action) {
    return editVersion(view, gesture, [&](PatternData& data, const Part&, const Scale& scale) {
        return action(data, scale);
    });
}

/// The history lives longer than the interface, so a new interface must not use the same numbers.
std::uint64_t TrackActions::newGesture() noexcept {
    static std::uint64_t last = 0;
    return ++last;
}

/// The action reads the data of the version and not the view, because the view can be one update older.
void TrackActions::clickStep(const SequencerView& view, int step) {
    const bool wasSelected = selectedStep_ == step;
    selectStep(step);
    editPattern(view, 0, [&](PatternData& data, const Scale& scale) -> PatternResult {
        if (isAfterEnd(data, view, step))
            return {};
        if (isStepEmpty(data, step)) {
            const int pitch = newPitch(view, data, step);
            setStepMuted(data, step, false);
            return addNote(data, step, pitch, scale);
        }
        return wasSelected ? setStepMuted(data, step, !isMuted(data, step)) : PatternResult{};
    });
}

void TrackActions::moveStep(const SequencerView& view, int from, int to) {
    const int numSteps = static_cast<int>(view.steps.size());
    if (from == to || from < 0 || from >= numSteps || to < 0 || to >= view.playedSteps)
        return;
    bool isMoved = false;
    editPattern(view, 0, [&](PatternData& data, const Scale&) -> PatternResult {
        if (isStepEmpty(data, from) && !isMuted(data, from))
            return {};
        isMoved = true;
        return exchangeSteps(data, from, to);
    });
    if (isMoved)
        selectStep(to);
}

void TrackActions::removeNotes(const SequencerView& view, int step) {
    editPattern(view, 0, [&](PatternData& data, const Scale&) { return octet::removeNotes(data, step); });
}

/// The copy also comes from the data of the version and not from the view.
void TrackActions::copyStep(const SequencerView& view, int step) {
    std::optional<StepCopy> copy;
    processor_.gate().edit([&](SessionController& c) {
        if (const auto* version = findVersion(c, view))
            copy = octet::copyStep(patternOf(*version), step, version->part.knobs);
    });
    if (!copy)
        return;
    copiedStep_ = std::move(copy);
    onAnnounce("Step " + juce::String(step + 1) + " copied.");
}

bool TrackActions::pasteStep(const SequencerView& view, int step) {
    if (!copiedStep_)
        return false;
    bool isPasted = false;
    editVersion(view, 0, [&](PatternData& data, const Part& part, const Scale& scale) -> PatternResult {
        if (isAfterEnd(data, view, step))
            return {};
        const auto result = octet::pasteStep(data, step, *copiedStep_, part.knobs, scale);
        isPasted = result.isPasted;
        return result.edit;
    });
    if (!isPasted)
        return false;
    selectStep(step);
    onAnnounce("Step " + juce::String(step + 1) + " pasted.");
    return true;
}

void TrackActions::resetNotes(const SequencerView& view) {
    editPattern(view, 0, [](PatternData& data, const Scale&) { return octet::resetNotes(data); });
}

void TrackActions::togglePitch(const SequencerView& view, int step, int pitch) {
    bool isAdded = false;
    editPattern(view, 0, [&](PatternData& data, const Scale& scale) -> PatternResult {
        const auto removed = octet::removeNotes(data, step, pitch, scale);
        if (removed.changed)
            return removed;
        const auto added = addNote(data, step, pitch, scale);
        isAdded = added.changed;
        return added;
    });
    if (isAdded)
        rememberPitch(view, pitch);
}

bool TrackActions::setSteps(const SequencerView& view, int steps, std::uint64_t gesture) {
    return editPattern(view, gesture, [&](PatternData& data, const Scale&) {
        return octet::setSteps(data, steps, view.sessionBars);
    });
}

void TrackActions::setPages(const SequencerView& view, int pages) {
    editPattern(view, 0, [&](PatternData& data, const Scale&) {
        return octet::setPages(data, pages, view.sessionBars);
    });
}

int TrackActions::newPitch(const SequencerView& view, const PatternData& data, int step) const {
    const auto last = lastPitches_.find(view.trackId);
    if (last == lastPitches_.end() || last->second.pitched != data.pitched)
        return proposePitch(data, step, view.scale, view.sessionBars);
    const auto& [pitch, pitched, scale] = last->second;
    return pitched ? remapNote(pitch, scale, view.scale) : pitch;
}

void TrackActions::rememberPitch(const SequencerView& view, int pitch) {
    lastPitches_[view.trackId] = {pitch, view.pitched, view.scale};
}

bool TrackActions::undo() {
    return useHistory(&SessionController::canUndo, &SessionController::undo);
}

bool TrackActions::redo() {
    return useHistory(&SessionController::canRedo, &SessionController::redo);
}

bool TrackActions::useHistory(bool (SessionController::*canDo)() const, HistoryStep step) {
    bool isPossible = false;
    std::optional<std::uint64_t> changed;
    editParameter([&](SessionController& c) {
        isPossible = (c.*canDo)();
        if (isPossible)
            changed = (c.*step)();
    });
    if (isPossible) {
        processor_.markProjectChanged();
        forgetStepProblem();
    }
    if (changed)
        select(*changed);
    return isPossible;
}

void TrackActions::setPrompt(std::uint64_t id, const juce::String& text) {
    bool isShown = false;
    editValue([&](SessionController& c) {
        isShown = true;
        c.setPrompt(id, text.toStdString());
    });
    if (isShown)
        processor_.markProjectChanged();
}

void TrackActions::setMatchHarmony(std::uint64_t id, bool isOn) {
    edit([&](SessionController& c) { c.setMatchHarmony(id, isOn); });
}

void TrackActions::setAdapt(std::uint64_t id, bool isOn) {
    edit([&](SessionController& c) { c.setAdapt(id, isOn); });
}

void TrackActions::setKeepComposition(std::uint64_t id, bool isOn) {
    edit([&](SessionController& c) { c.setKeepComposition(id, isOn); });
}

void TrackActions::generate(std::uint64_t id) {
    if (askedTrack_)
        return;
    if (onBeforeGenerate)
        onBeforeGenerate();
    if (const auto model = processor_.connection().view(); mustAskBeforeUpload(id, model))
        askBeforeUpload(id, model);
    else
        generateNow(id);
}

void TrackActions::generateNow(std::uint64_t id) {
    if (processor_.connection().provider() != nullptr)
        processor_.generate(id);
    else if (onModelNeeded)
        onModelNeeded();
}

void TrackActions::cancel(std::uint64_t id) {
    edit([&](SessionController& c) { c.cancelWork(id); });
}

// --- the explanation (F12) ---

void TrackActions::explain(std::uint64_t id) {
    if (processor_.connection().provider() != nullptr)
        processor_.explain(id);
    else if (onModelNeeded)
        onModelNeeded();
}

/// The session does not change, so the host hears nothing (H6).
void TrackActions::cancelExplanation(std::uint64_t id) {
    processor_.gate().edit([&](SessionController& c) { c.cancelExplanation(id); });
}

bool TrackActions::isCodeShown() const {
    return processor_.isCodeShown();
}

void TrackActions::setCodeShown(bool isShown) {
    processor_.setCodeShown(isShown);
}

// --- the audio file in the prompt (F5) ---

void TrackActions::loadAudio(std::uint64_t id) {
    // The user can open a different session during the dialog, for example in the host.
    onChooseAudio([this, id, session = sessionNumber_,
                   owner = juce::Component::SafePointer<juce::Component>(&owner_)](const juce::File& file) {
        if (owner == nullptr)
            return;
        AudioSource source;
        source.path = file.getFullPathName().toStdString();
        source.name = file.getFileName().toStdString();
        processor_.startAudio(id, std::move(source), true, session);
    });
}

void TrackActions::setAudioStart(const TrackView& track, double seconds) {
    std::optional<AudioSource> source;
    processor_.gate().edit([&](SessionController& c) {
        const auto* audio = c.sessionNumber() == track.sessionNumber ? c.audio(track.id) : nullptr;
        if (audio != nullptr)
            source = audio->pending ? audio->pending->source : audio->source;
    });
    if (!source)
        return;
    source->start = seconds;
    processor_.startAudio(track.id, std::move(*source), false, track.sessionNumber);
}

void TrackActions::setAudioMode(std::uint64_t id, AudioMode mode) {
    editAudio([&](SessionController& c) { c.setAudioMode(id, mode); });
}

void TrackActions::removeAudio(std::uint64_t id) {
    editAudio([&](SessionController& c) { c.removeAudio(id); });
}

/// Only if the next generation can really send audio: the measurement of the clip is ready, and the model can
/// accept it.
bool TrackActions::mustAskBeforeUpload(std::uint64_t id, const ModelConnection::View& model) {
    if (!onUploadQuestion || processor_.connection().mayUploadAudio() ||
        model.audioInput().value_or(AudioInput::none) == AudioInput::none)
        return false;
    bool isReady = false;
    processor_.gate().edit([&](SessionController& c) {
        const auto* audio = c.audio(id);
        isReady = audio != nullptr && audio->clip != nullptr && !audio->needsMeasure &&
                  !audio->isUploadRefused;
    });
    return isReady;
}

bool TrackActions::AskedTrack::isIn(const SessionController& controller) const {
    return controller.sessionNumber() == session && controller.session().find(id) != nullptr;
}

bool TrackActions::isQuestionOutOfDate(const SessionController& controller) const {
    return askedTrack_ && !askedTrack_->isIn(controller);
}

/// The model can change while the question is open, for example in a different instance. "Send audio" is then
/// an answer about the wrong provider, and GrooveLM starts again.
void TrackActions::askBeforeUpload(std::uint64_t id, const ModelConnection::View& model) {
    AskedTrack asked{0, id};
    processor_.gate().edit([&](SessionController& c) { asked.session = c.sessionNumber(); });
    askedTrack_ = asked;
    const auto question = uploadQuestionText(model);
    onUploadQuestion(question, [this, asked, question, route = model.route](UploadAnswer answer) {
        askedTrack_.reset();
        if (answer == UploadAnswer::cancel)
            return;
        // The track or the session can be gone in the meantime. There is then also no permission.
        bool isThere = false;
        processor_.gate().edit([&](SessionController& c) {
            isThere = asked.isIn(c);
            if (isThere && answer == UploadAnswer::onlyValues)
                c.refuseAudioUpload(asked.id);
        });
        if (!isThere)
            return;
        const auto isAsked = [&](const auto& view) {
            return view.route == route && uploadQuestionText(view) == question;
        };
        const bool mustAskAgain =
            answer == UploadAnswer::sendAudio && !processor_.connection().permitAudio(isAsked);
        mustAskAgain ? generate(asked.id) : generateNow(asked.id);
    });
}

void TrackActions::selectVersion(std::uint64_t id, int versionNumber) {
    edit([&](SessionController& c) {
        if (const auto* track = c.session().find(id))
            for (std::size_t i = 0; i < track->versions.size(); ++i)
                if (track->versions[i].number == versionNumber)
                    return c.selectVersion(id, static_cast<int>(i));
    });
}

void TrackActions::copyToClipboard(std::uint64_t id) {
    std::string text;
    processor_.gate().edit([&](SessionController& c) {
        const auto* track = c.session().find(id);
        if (const auto* version = track != nullptr ? track->current() : nullptr)
            text = writePart(version->part, track->prompt);
    });
    if (text.empty())
        processor_.setNotice("The track is empty. There is nothing to copy.");
    else
        juce::SystemClipboard::copyTextToClipboard(juce::String::fromUTF8(text.c_str()));
}

void TrackActions::pasteFromClipboard(std::uint64_t id) {
    const auto text = juce::SystemClipboard::getTextFromClipboard();
    if (text.trim().isEmpty()) {
        processor_.setNotice("The clipboard has no text. Copy a track in the JSON format first.");
        return;
    }
    edit([&](SessionController& c) { c.importPart(id, text.toStdString()); });
}

void TrackActions::loadExample(std::uint64_t id, int index) {
    edit([&](SessionController& c) { c.loadExample(id, index); });
}

void TrackActions::setVolume(std::uint64_t id, double value) {
    editValue([&](SessionController& c) { c.setVolume(id, value); });
}

void TrackActions::setPan(std::uint64_t id, double value) {
    editValue([&](SessionController& c) { c.setPan(id, value); });
}

void TrackActions::toggleMute(const TrackView& track) {
    editInGesture(track, Param::mute, [&](SessionController& c) { c.setMute(track.id, !track.mute); });
}

void TrackActions::toggleSolo(const TrackView& track) {
    editInGesture(track, Param::solo, [&](SessionController& c) { c.setSolo(track.id, !track.solo); });
}

void TrackActions::setKnob(const TrackView& track, int knob, double position) {
    const auto isLocked = [&](const SessionController& c) {
        const auto& knobs = c.session().find(track.id)->current()->part.knobs;
        return knobs[static_cast<std::size_t>(knob)].locked;
    };
    bool lockChanged = false;
    editKnob(track, [&](SessionController& c) {
        const bool before = isLocked(c);
        c.setKnobPosition(track.id, knob, position, true);
        lockChanged = isLocked(c) != before;
    });
    // The lock is not a parameter. At the end of the range, the host gets no other message.
    if (lockChanged)
        processor_.markProjectChanged();
}

void TrackActions::resetKnob(const TrackView& track, int knob) {
    editKnob(track, [&](SessionController& c) { c.resetKnob(track.id, knob); });
}

void TrackActions::setKnobLocked(const TrackView& track, int knob, bool locked) {
    if (editKnob(track, [&](SessionController& c) { c.setKnobLocked(track.id, knob, locked); }))
        processor_.markProjectChanged();
}

// --- presets (F3) ---

void TrackActions::loadPreset(std::uint64_t id, const Preset& preset) {
    edit([&](SessionController& c) { c.loadPreset(id, preset); });
}

/// The session does not change, so the host must not hear of it.
void TrackActions::savePreset(std::uint64_t id, PresetContent content) {
    int number = 0;
    std::optional<TrackVersion> version;
    processor_.gate().edit([&](SessionController& c) {
        const auto* track = c.session().find(id);
        if (track == nullptr || track->current() == nullptr)
            return;
        number = track->slot + 1;
        version = *track->current();
    });
    if (!version || !canSave(*version, content) || !onPresetSave)
        return;
    const auto title = juce::String::fromUTF8(version->part.title.c_str());
    onPresetSave(makePreset(*version, content), processor_.presets().freeName(title),
                 describe(content, number));
}

juce::PopupMenu TrackActions::makeSaveMenu(std::uint64_t id, const PresetTarget& target) {
    juce::PopupMenu menu;
    for (const auto content : kPresetContents)
        menu.addItem(saveItemText(content), target.version && canSave(*target.version, content), false,
                     whileOpen([this, id, content] { savePreset(id, content); }));
    return menu;
}

juce::PopupMenu TrackActions::makeLoadMenu(std::uint64_t id, const PresetTarget& target,
                                           PresetContent content, const PresetStore::Listing& listing) {
    juce::PopupMenu menu;
    const bool needsPatch = content == PresetContent::composition && !target.hasSound;
    if (needsPatch)
        addDisabledItem(menu, "Load a patch first");
    for (const auto& entry : listing.entries)
        if (entry.preset != nullptr && contentOf(*entry.preset) == content)
            addPresetItem(menu, id, target, entry);
    if (menu.getNumItems() == (needsPatch ? 1 : 0))
        addDisabledItem(menu, "No presets");
    return menu;
}

void TrackActions::addPresetItem(juce::PopupMenu& menu, std::uint64_t id, const PresetTarget& target,
                                 const PresetStore::Entry& entry) {
    const Preset& preset = *entry.preset;
    auto text = entry.name + presetAddition(preset);
    const bool fits = !preset.patch || preset.patch->backendId == target.backendId;
    if (!fits)
        text << " (needs the backend \"" << juce::String::fromUTF8(preset.patch->backendId.c_str()) << "\")";
    // The item keeps the preset, so the file can disappear while the menu is open.
    menu.addItem(text, fits && (preset.patch || target.hasSound), false,
                 whileOpen([this, id, kept = entry.preset] { loadPreset(id, *kept); }));
}

juce::PopupMenu TrackActions::makeFactoryMenu(std::uint64_t id, const PresetTarget& target) {
    juce::PopupMenu menu;
    for (const FactoryGroup& group : factoryPresets()) {
        juce::PopupMenu presets;
        for (const auto& entry : group.entries)
            if (entry.preset != nullptr) // a test examines all files
                addPresetItem(presets, id, target, entry);
        menu.addSubMenu(group.name, presets);
    }
    return menu;
}

juce::PopupMenu TrackActions::makePresetMenu(std::uint64_t id) {
    PresetTarget target;
    processor_.gate().edit([&](SessionController& c) {
        target.backendId = c.session().backendId;
        const auto* track = c.session().find(id);
        if (track == nullptr || track->current() == nullptr)
            return;
        target.hasSound = canAdapt(c.session(), *track);
        target.version = *track->current();
    });
    const auto* backend = processor_.registry().find(target.backendId);
    target.isBackendReady = backend != nullptr && backend->unavailableReason().empty();
    const auto listing = processor_.presets().list();

    juce::PopupMenu menu;
    menu.addSubMenu("Save as preset", makeSaveMenu(id, target), target.version.has_value());
    menu.addSeparator();
    for (const auto content : kPresetContents)
        menu.addSubMenu(loadMenuText(content), makeLoadMenu(id, target, content, listing),
                        target.isBackendReady);
    menu.addSubMenu("Factory library", makeFactoryMenu(id, target), target.isBackendReady);
    menu.addSubMenu("Examples", makeExampleMenu(id, target.backendId));
    juce::PopupMenu notUsable;
    for (const auto& entry : listing.entries)
        if (entry.preset == nullptr)
            addDisabledItem(notUsable, entry.name + ": " + entry.problem);
    if (const int count = notUsable.getNumItems(); count > 0)
        menu.addSubMenu("Not usable (" + juce::String(count) + ")", notUsable);
    if (!listing.isComplete)
        addDisabledItem(menu, "GrooveLM shows only the first " +
                                  juce::String(static_cast<int>(PresetStore::kMaxFiles)) + " presets.");
    menu.addSeparator();
    menu.addItem("Show presets in Finder", whileOpen([this] { processor_.presets().showInFinder(); }));
    return menu;
}

// --- menus ---

std::function<void()> TrackActions::whileOpen(std::function<void()> action) const {
    return [owner = juce::Component::SafePointer<juce::Component>(&owner_), action = std::move(action)] {
        if (owner != nullptr)
            action();
    };
}

juce::PopupMenu TrackActions::makeExampleMenu(std::uint64_t id, const std::string& backendId) {
    juce::PopupMenu menu;
    const auto* backend = processor_.registry().find(backendId);
    const auto examples = backend != nullptr ? backend->examples() : std::vector<TrackVersion>();
    for (std::size_t i = 0; i < examples.size(); ++i)
        menu.addItem(juce::String::fromUTF8(examples[i].part.title.c_str()),
                     whileOpen([this, id, i] { loadExample(id, static_cast<int>(i)); }));
    if (examples.empty())
        addDisabledItem(menu, "This backend has no examples");
    return menu;
}

void TrackActions::showPresetMenu(std::uint64_t id, juce::Component& target) {
    auto menu = makePresetMenu(id);
    onShowMenu(menu, target);
}

void TrackActions::showTrackMenu(std::uint64_t id, juce::Component& target) {
    int index = -1;
    int count = 0;
    bool hasPart = false;
    processor_.gate().edit([&](SessionController& c) {
        index = indexOf(c.session(), id);
        count = static_cast<int>(c.session().tracks.size());
        const auto* track = c.session().find(id);
        hasPart = track != nullptr && track->current() != nullptr;
    });
    if (index < 0)
        return;

    juce::PopupMenu menu;
    menu.addItem("Duplicate", count < kMaxTracks, false, whileOpen([this, id] { duplicate(id); }));
    menu.addItem("Remove", whileOpen([this, id] { remove(id); }));
    menu.addSeparator();
    menu.addItem("Move left", index > 0, false, whileOpen([this, id] { moveBy(id, -1); }));
    menu.addItem("Move right", index + 1 < count, false, whileOpen([this, id] { moveBy(id, 1); }));
    menu.addSeparator();
    menu.addItem("Copy track", hasPart, false, whileOpen([this, id] { copyToClipboard(id); }));
    menu.addItem("Paste track", whileOpen([this, id] { pasteFromClipboard(id); }));
    menu.addSubMenu("Presets", makePresetMenu(id));
    onShowMenu(menu, target);
}

} // namespace octet
