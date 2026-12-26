#include "ui/TrackView.h"
#include "ui/AudioText.h"
#include "ui/ModelState.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

namespace octet {
namespace {

constexpr int kMaxTooltipPrompt = 600; // characters, so that the tooltip fits on the screen (F14)

juce::String toText(std::string_view text) {
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

bool isWorking(TrackPhase phase) {
    switch (phase) {
    case TrackPhase::loading:
    case TrackPhase::reading:
    case TrackPhase::writing:
    case TrackPhase::checking:
    case TrackPhase::repairing:
        return true;
    case TrackPhase::empty:
    case TrackPhase::ready:
    case TrackPhase::needsGeneration:
    case TrackPhase::unavailable:
        break;
    }
    return false;
}

std::vector<StepView> makeSteps(const Part& part, int pages) {
    const int numSteps = pages * kStepsPerBar;
    std::vector<StepView> steps(static_cast<std::size_t>(numSteps));
    for (const auto& note : part.notes) {
        const int step = stepOf(part, note);
        if (step >= 0 && step < numSteps) {
            auto& velocity = steps[static_cast<std::size_t>(step)].velocity;
            velocity = std::max(velocity, static_cast<float>(note.velocity));
        }
    }
    for (const int step : part.mutedSteps)
        if (step >= 0 && step < numSteps)
            steps[static_cast<std::size_t>(step)].muted = true;
    return steps;
}

/// The number of steps on the pages of the view that have their own value of each knob.
std::array<int, kKnobCount> countStepValues(const Part& part, int pages) {
    std::array<int, kKnobCount> counts{};
    for (const auto& settings : part.stepSettings)
        for (std::size_t i = 0; i < counts.size(); ++i)
            if (settings.step < pages * kStepsPerBar && settings.values[i])
                ++counts[i];
    return counts;
}

/// The locks and the steps on the pages of the view that have a value for a knob of the knob page.
KnobPageViews countMarks(const Part& part, int pages) {
    auto views = makeKnobPageViews(part.knobs);
    if (!part.knobs.hasPages())
        return views;
    for (const auto& settings : part.stepSettings) {
        if (settings.step >= pages * kStepsPerBar)
            continue;
        for (std::size_t page = 0; page < views.size(); ++page) {
            const auto* first = settings.values.data() + page * kKnobsPerPage;
            views[page].stepsWithValue += std::any_of(first, first + kKnobsPerPage, [](const auto& value) {
                return value.has_value();
            });
        }
    }
    return views;
}

/// Ascending, and each pitch one time.
std::vector<int> pitchesOf(const std::vector<Note>& notes) {
    std::set<int> pitches;
    for (const Note& note : notes)
        pitches.insert(note.pitch);
    return {pitches.begin(), pitches.end()};
}

/// Puts the content of the part into the steps of the view.
void fillSteps(SequencerView& view, const Part& part) {
    const auto stepAt = [&](int step) {
        const bool isShown = step >= 0 && step < static_cast<int>(view.steps.size());
        return isShown ? &view.steps[static_cast<std::size_t>(step)] : nullptr;
    };
    for (Note note : part.notes)
        if (auto* step = stepAt(stepOf(part, note))) {
            if (part.pitched)
                note.pitch = remapNote(note.pitch, part.scale, view.scale);
            step->notes.push_back(note);
        }
    // Stable: two equal notes keep their order while the user changes one of them.
    for (auto& step : view.steps)
        std::stable_sort(step.notes.begin(), step.notes.end(), [](const Note& a, const Note& b) {
            return std::tie(a.pitch, a.start) < std::tie(b.pitch, b.start);
        });
    for (const int muted : part.mutedSteps)
        if (auto* step = stepAt(muted))
            step->muted = true;
    for (const auto& settings : part.stepSettings)
        if (auto* step = stepAt(settings.step))
            step->settings = settings;
}

SequencerView makeSequencerView(const SessionController& controller, const Track& track) {
    const Session& session = controller.session();
    SequencerView view;
    view.sessionNumber = controller.sessionNumber();
    view.trackId = track.id;
    view.slot = track.slot;
    view.scale = session.scale;
    view.sessionBars = session.bars;
    view.pages = session.bars;
    const auto* version = track.current();
    if (version != nullptr) {
        const Part& part = version->part;
        view.version = version->number;
        view.pitched = part.pitched;
        view.hasKnobPages = part.knobs.hasPages();
        view.pages = std::clamp(part.bars, 1, session.bars);
        view.playedSteps = playedSteps(part, session.bars);
        view.canResetNotes = version->modelNotes.has_value();
        if (!part.pitched)
            view.drums = pitchesOf(part.notes);
    } else {
        view.playedSteps = view.pages * kStepsPerBar;
    }
    view.steps.resize(static_cast<std::size_t>(view.pages * kStepsPerBar));
    for (std::size_t i = 0; i < view.steps.size(); ++i)
        view.steps[i].settings.step = static_cast<int>(i);
    if (version != nullptr)
        fillSteps(view, version->part);
    return view;
}

juce::String stateText(const Track& track, const TrackStatus& status) {
    const auto* version = track.current();
    if (status.phase != TrackPhase::ready || version == nullptr)
        return toText(name(status.phase));
    const auto number = " v" + juce::String(version->number);
    if (status.failed)
        return "error, plays" + number;
    return (track.mute ? juce::String("muted") : toText(name(version->origin))) + number;
}

GenerateAction generateActionOf(const Session& session, const Track& track, bool hasModel) {
    if (!hasModel)
        return GenerateAction::connectModel;
    const auto* version = track.current();
    const bool isPromptOfVersion =
        version != nullptr && !track.prompt.empty() && version->prompt == track.prompt;
    // "Again" is only for the same kind of work: "darker" alone does not describe a new sound (F4).
    const bool isAdapted = version != nullptr && version->adaptedFrom;
    if (isAdaptOn(session, track))
        return isPromptOfVersion && isAdapted ? GenerateAction::adaptAgain : GenerateAction::adapt;
    return isPromptOfVersion && !isAdapted ? GenerateAction::generateAgain : GenerateAction::generate;
}

/// During a measurement, the view shows the file and the start that the user selected last.
AudioView makeAudioView(const TrackAudio& audio, const ModelConnection::View& model) {
    const auto& source = audio.pending ? audio.pending->source : audio.source;
    AudioView view;
    view.name = toText(source.name);
    view.mode = audio.mode;
    view.duration = source.duration;
    view.start = source.start;
    view.overview = source.overview;
    view.isMeasuring = audio.needsMeasure;
    view.hasClip = audio.clip != nullptr;
    view.problem = toText(audio.problem);
    view.destination = audioDestination(model, audio.isUploadRefused);
    return view;
}

TrackView makeTrackView(const SessionController& controller, const Track& track,
                        const ModelConnection::View& model) {
    const auto status = controller.status(track.id);
    const int sessionBars = controller.session().bars;
    TrackView view;
    view.sessionNumber = controller.sessionNumber();
    view.id = track.id;
    view.slot = track.slot;
    view.prompt = toText(track.prompt);
    view.volume = track.volume;
    view.pan = track.pan;
    view.mute = track.mute;
    view.solo = track.solo;
    view.matchHarmony = track.matchHarmony;
    view.canAdapt = canAdapt(controller.session(), track);
    view.isAdaptOn = isAdaptOn(controller.session(), track);
    view.keepsComposition = track.keepComposition;
    view.state = stateText(track, status);
    view.message = toText(status.message);
    view.failed = status.failed;
    view.working = isWorking(status.phase);
    view.generateAction = generateActionOf(controller.session(), track, hasModel(model));
    if (const auto* audio = controller.audio(track.id))
        view.audio = makeAudioView(*audio, model);
    view.title = "Empty track";
    if (const auto* version = track.current()) {
        const auto& part = version->part;
        view.hasPart = true;
        view.version = version->number;
        view.title = toText(part.title);
        view.knobs = part.knobs;
        view.pages = std::clamp(part.bars, 1, sessionBars);
        view.stepsWithValue = countStepValues(part, view.pages);
        view.knobPages = countMarks(part, view.pages);
        view.playedSteps = playedSteps(part, sessionBars);
        view.steps = makeSteps(part, view.pages);
    } else {
        view.pages = sessionBars;
        view.playedSteps = sessionBars * kStepsPerBar;
        view.steps.resize(static_cast<std::size_t>(view.playedSteps));
    }
    return view;
}

/// `place` is the name of the knob in the code, for example "knob 1".
juce::String knobSummary(const Knob& knob, const juce::String& place) {
    return "; " + place + " " + toText(knob.label) + " " + juce::String(knob.min, 3) + ".." +
           juce::String(knob.max, 3) + (knob.unit.empty() ? juce::String() : " " + toText(knob.unit)) + "\n";
}

/// The user sees the code of a new sound first, because its list of knobs has 16 lines (F7).
juce::String makeCode(const TrackVersion& version) {
    const auto& part = version.part;
    juce::String text;
    text << "; " << (part.pitched ? "pitched" : "drums") << ", written in " << toText(displayName(part.scale))
         << ", " << toText(displayLength(part.steps)) << ", " << countNotes(part) << " notes\n";
    const bool hasPages = part.knobs.hasPages();
    if (!hasPages)
        for (std::size_t i = 0; i < part.knobs.size(); ++i)
            text << knobSummary(part.knobs[i], "knob " + juce::String(i + 1));
    for (const auto& section : part.code)
        text << "\n; --- " << toText(section.name) << " ---\n"
             << (section.text.empty() ? juce::String("; none") : toText(section.text)) << "\n";
    if (hasPages) {
        text << "\n; --- knobs ---\n";
        for (std::size_t i = 0; i < part.knobs.size(); ++i)
            text << knobSummary(part.knobs[i],
                                "kK" + juce::String(i + 1) + " " + toText(displayPlace(i, true)));
    }
    return text;
}

ExplainAction explainActionOf(const ExplanationView& view, bool hasModel) {
    if (!view.canExplain())
        return ExplainAction::explain; // the button is disabled
    if (!hasModel)
        return ExplainAction::connectModel;
    if (view.problem.isNotEmpty())
        return ExplainAction::tryAgain;
    return view.hasText() ? ExplainAction::explainAgain : ExplainAction::explain;
}

ExplanationView makeExplanationView(const SessionController& controller, const Track& track, bool hasModel) {
    const auto status = controller.status(track.id);
    ExplanationView view;
    view.modules = toText(controller.modulesLine(track.id));
    view.isWorking = status.isExplaining;
    view.problem = toText(status.explanationProblem);
    if (const auto* version = track.current()) {
        view.hasPart = true;
        if (status.explainedVersion != version->number)
            view.otherVersion = status.explainedVersion;
        if (const auto& explanation = version->explanation) {
            view.soundDesign = toText(explanation->soundDesign);
            view.composition = toText(explanation->composition);
            view.isOutdated = explanation->isOutdated;
        }
    }
    view.action = explainActionOf(view, hasModel);
    return view;
}

VersionView makeVersionView(const TrackVersion& version, bool isCurrent, const std::string& backendId) {
    VersionView view;
    view.number = version.number;
    view.origin = toText(name(version.origin));
    view.current = isCurrent;
    view.playable = version.backendId == backendId;
    view.writer = toText(version.provider + " " + version.model).trim();
    view.details = toText(version.part.title);
    if (!view.playable)
        view.details << ", needs backend " << toText(version.backendId);
    if (!version.prompt.empty())
        view.details << ": " << toText(version.prompt);
    return view;
}

} // namespace

KnobPageViews makeKnobPageViews(const KnobList& knobs) {
    KnobPageViews views;
    if (knobs.hasPages())
        for (std::size_t i = 0; i < knobs.size(); ++i)
            views[i / kKnobsPerPage].lockedKnobs += knobs[i].locked;
    return views;
}

int firstKnobOf(const KnobList& knobs, KnobPage page) {
    return knobs.hasPages() ? static_cast<int>(page) * kKnobsPerPage : 0;
}

int playingStep(double beat, int playedSteps) {
    if (beat < 0.0 || playedSteps <= 0)
        return -1;
    constexpr double kStepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
    return static_cast<int>(std::fmod(std::floor(beat * kStepsPerBeat), playedSteps));
}

juce::String name(GenerateAction action) {
    switch (action) {
    case GenerateAction::connectModel:
        return "Connect a model";
    case GenerateAction::generate:
        return "Generate";
    case GenerateAction::generateAgain:
        return "Generate again";
    case GenerateAction::adapt:
        return "Adapt";
    case GenerateAction::adaptAgain:
        return "Adapt again";
    }
    return {};
}

juce::String name(ExplainAction action) {
    switch (action) {
    case ExplainAction::explain:
        return "Explain sound design and composition";
    case ExplainAction::connectModel:
        return "Connect a model";
    case ExplainAction::explainAgain:
        return "Explain again";
    case ExplainAction::tryAgain:
        return "Try again";
    }
    return {};
}

/// Without the line breaks of the prompt, because a tooltip with many lines does not fit on the screen.
juce::String titleTooltip(const TrackView& view) {
    auto lines = juce::StringArray::fromLines(view.prompt);
    lines.trim();
    lines.removeEmptyStrings();
    auto text = lines.joinIntoString(" ");
    if (text.length() > kMaxTooltipPrompt)
        text = text.substring(0, kMaxTooltipPrompt) + juce::String::charToString(0x2026); // an ellipsis
    if (text.isNotEmpty() && view.message.isNotEmpty())
        text << "\n\n";
    return text + view.message;
}

const TrackView* SessionView::find(std::uint64_t id) const {
    const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const auto& t) { return t.id == id; });
    return found == tracks.end() ? nullptr : &*found;
}

SessionView makeSessionView(const SessionController& controller, std::uint64_t selectedTrack,
                            const ModelConnection::View& model) {
    const auto& session = controller.session();
    SessionView view;
    view.sessionNumber = controller.sessionNumber();
    view.tempo = session.tempo;
    view.scale = session.scale;
    view.bars = session.bars;
    view.backendId = session.backendId;
    view.busy = controller.isBusy();
    view.canUndoRemove = controller.canUndoRemove();
    view.hasModel = hasModel(model);
    view.tracks.reserve(session.tracks.size());
    for (const auto& track : session.tracks)
        view.tracks.push_back(makeTrackView(controller, track, model));

    if (const auto* track = session.find(selectedTrack)) {
        for (int i = static_cast<int>(track->versions.size()) - 1; i >= 0; --i)
            view.versions.push_back(makeVersionView(track->versions[static_cast<std::size_t>(i)],
                                                    i == track->currentVersion, session.backendId));
        view.sequencer = makeSequencerView(controller, *track);
        if (const auto* version = track->current())
            view.code = makeCode(*version);
        view.explanation = makeExplanationView(controller, *track, view.hasModel);
    }
    return view;
}

} // namespace octet
