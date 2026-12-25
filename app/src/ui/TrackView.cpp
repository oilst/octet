#include "ui/TrackView.h"
#include <algorithm>

namespace octet {
namespace {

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

TrackView makeTrackView(const SessionController& controller, const Track& track, bool hasModel) {
    const auto status = controller.status(track.id);
    const int sessionBars = controller.session().bars;
    TrackView view;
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
    view.generateAction = generateActionOf(controller.session(), track, hasModel);
    view.title = "Empty track";
    if (const auto* version = track.current()) {
        const auto& part = version->part;
        view.hasPart = true;
        view.title = toText(part.title);
        view.knobs = part.knobs;
        view.pages = std::clamp(part.bars, 1, sessionBars);
        view.playedSteps = playedSteps(part, sessionBars);
        view.steps = makeSteps(part, view.pages);
    } else {
        view.pages = sessionBars;
        view.playedSteps = sessionBars * kStepsPerBar;
        view.steps.resize(static_cast<std::size_t>(view.playedSteps));
    }
    return view;
}

juce::String knobSummary(const Knob& knob, int number) {
    return "knob " + juce::String(number) + " " + toText(knob.label) + " " + juce::String(knob.min, 3) +
           ".." + juce::String(knob.max, 3) + (knob.unit.empty() ? juce::String() : " " + toText(knob.unit));
}

juce::String makeCode(const TrackVersion& version) {
    const auto& part = version.part;
    juce::String text;
    text << "; " << (part.pitched ? "pitched" : "drums") << ", written in " << toText(displayName(part.scale))
         << ", " << toText(displayLength(part.steps)) << ", " << countNotes(part) << " notes\n";
    for (int i = 0; i < kKnobCount; ++i)
        text << "; " << knobSummary(part.knobs[static_cast<std::size_t>(i)], i + 1) << "\n";
    for (const auto& section : part.code)
        text << "\n; --- " << toText(section.name) << " ---\n"
             << (section.text.empty() ? juce::String("; none") : toText(section.text)) << "\n";
    return text;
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

const TrackView* SessionView::find(std::uint64_t id) const {
    const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const auto& t) { return t.id == id; });
    return found == tracks.end() ? nullptr : &*found;
}

SessionView makeSessionView(const SessionController& controller, std::uint64_t selectedTrack, bool hasModel) {
    const auto& session = controller.session();
    SessionView view;
    view.tempo = session.tempo;
    view.scale = session.scale;
    view.bars = session.bars;
    view.backendId = session.backendId;
    view.busy = controller.isBusy();
    view.canUndoRemove = controller.canUndoRemove();
    view.tracks.reserve(session.tracks.size());
    for (const auto& track : session.tracks)
        view.tracks.push_back(makeTrackView(controller, track, hasModel));

    if (const auto* track = session.find(selectedTrack)) {
        for (int i = static_cast<int>(track->versions.size()) - 1; i >= 0; --i)
            view.versions.push_back(makeVersionView(track->versions[static_cast<std::size_t>(i)],
                                                    i == track->currentVersion, session.backendId));
        if (const auto* version = track->current())
            view.code = makeCode(*version);
    }
    return view;
}

} // namespace octet
