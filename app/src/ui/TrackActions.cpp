#include "ui/TrackActions.h"
#include <algorithm>
#include <memory>

namespace octet {
namespace {

int indexOf(const Session& session, std::uint64_t id) {
    for (std::size_t i = 0; i < session.tracks.size(); ++i)
        if (session.tracks[i].id == id)
            return static_cast<int>(i);
    return -1;
}

} // namespace

TrackActions::TrackActions(PluginProcessor& processor, juce::Component& owner)
    : processor_(processor), owner_(owner) {}

template <typename Action> void TrackActions::edit(Action&& action) {
    processor_.editSession(std::forward<Action>(action));
}

template <typename Action> void TrackActions::editParameter(Action&& action) {
    processor_.editParameter(std::forward<Action>(action));
}

template <typename Action>
void TrackActions::editInGesture(const TrackView& track, Param kind, Action&& action) {
    processor_.beginParameterGesture(track.slot, kind);
    editParameter(std::forward<Action>(action));
    processor_.endParameterGesture(track.slot, kind);
}

void TrackActions::connectGesture(ValueControl& control, const TrackView& track, Param kind) {
    // The view can change during a drag. The gesture must end on the parameter on which it started, because
    // that parameter ignores the host until then.
    const auto slot = std::make_shared<int>(0);
    control.onGestureStart = [this, &track, kind, slot] {
        *slot = track.slot;
        processor_.beginParameterGesture(*slot, kind);
    };
    control.onGestureEnd = [this, kind, slot] { processor_.endParameterGesture(*slot, kind); };
}

TrackActions::Param TrackActions::knobParam(int knob) {
    return static_cast<Param>(static_cast<int>(Param::knob1) + knob);
}

void TrackActions::select(std::uint64_t id) {
    if (std::exchange(selected_, id) != id && onSelectionChanged)
        onSelectionChanged();
}

void TrackActions::keepSelectionValid(const Session& session) {
    if (session.find(selected_) == nullptr && !session.tracks.empty())
        select(session.tracks.front().id);
}

void TrackActions::addTrack() {
    std::optional<std::uint64_t> added;
    edit([&](SessionController& c) { added = c.addTrack(); });
    if (added)
        select(*added);
}

void TrackActions::duplicate(std::uint64_t id) {
    std::optional<std::uint64_t> added;
    edit([&](SessionController& c) { added = c.duplicateTrack(id); });
    if (added)
        select(*added);
    else
        processor_.setNotice("Octet cannot duplicate the track. A session has at most 16 tracks.");
}

void TrackActions::remove(std::uint64_t id) {
    edit([&](SessionController& c) {
        const int index = indexOf(c.session(), id);
        const auto& tracks = c.session().tracks;
        if (selected_ == id && tracks.size() > 1)
            selected_ = tracks[static_cast<std::size_t>(index > 0 ? index - 1 : 1)].id;
        c.removeTrack(id);
    });
    if (onSelectionChanged)
        onSelectionChanged();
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
}

void TrackActions::setPrompt(std::uint64_t id, const juce::String& text) {
    edit([&](SessionController& c) { c.setPrompt(id, text.toStdString()); });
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
    if (onBeforeGenerate)
        onBeforeGenerate();
    if (processor_.connection().provider() != nullptr)
        processor_.generate(id);
    else if (onModelNeeded)
        onModelNeeded();
}

void TrackActions::cancel(std::uint64_t id) {
    edit([&](SessionController& c) { c.cancelWork(id); });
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
    editParameter([&](SessionController& c) { c.setVolume(id, value); });
}

void TrackActions::setPan(std::uint64_t id, double value) {
    editParameter([&](SessionController& c) { c.setPan(id, value); });
}

void TrackActions::toggleMute(const TrackView& track) {
    editInGesture(track, Param::mute, [&](SessionController& c) { c.setMute(track.id, !track.mute); });
}

void TrackActions::toggleSolo(const TrackView& track) {
    editInGesture(track, Param::solo, [&](SessionController& c) { c.setSolo(track.id, !track.solo); });
}

void TrackActions::setKnob(std::uint64_t id, int knob, double position) {
    const auto isLocked = [&](const Session& session) {
        const auto* track = session.find(id);
        const auto* version = track != nullptr ? track->current() : nullptr;
        return version != nullptr && version->part.knobs[static_cast<std::size_t>(knob)].locked;
    };
    bool lockChanged = false;
    editParameter([&](SessionController& c) {
        const bool before = isLocked(c.session());
        c.setKnobPosition(id, knob, position, true);
        lockChanged = isLocked(c.session()) != before;
    });
    // The lock is not a parameter. At the end of the range, the host gets no other message.
    if (lockChanged)
        processor_.markProjectChanged();
}

void TrackActions::resetKnob(std::uint64_t id, int knob) {
    editParameter([&](SessionController& c) { c.resetKnob(id, knob); });
}

void TrackActions::setKnobLocked(std::uint64_t id, int knob, bool locked) {
    edit([&](SessionController& c) { c.setKnobLocked(id, knob, locked); });
}

juce::PopupMenu TrackActions::makeExampleMenu(std::uint64_t id) {
    juce::PopupMenu menu;
    std::string backendId;
    processor_.gate().edit([&](SessionController& c) { backendId = c.session().backendId; });
    const auto* backend = processor_.registry().find(backendId);
    const auto examples = backend != nullptr ? backend->examples() : std::vector<TrackVersion>();
    const juce::Component::SafePointer<juce::Component> owner(&owner_);
    for (std::size_t i = 0; i < examples.size(); ++i)
        menu.addItem(juce::String::fromUTF8(examples[i].part.title.c_str()), [this, owner, id, i] {
            if (owner != nullptr)
                loadExample(id, static_cast<int>(i));
        });
    if (examples.empty())
        menu.addItem("This backend has no examples", false, false, nullptr);
    return menu;
}

void TrackActions::showExampleMenu(std::uint64_t id, juce::Component& target) {
    auto menu = makeExampleMenu(id);
    menu.setLookAndFeel(&owner_.getLookAndFeel());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target));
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

    // The interface can close while the menu is open.
    const juce::Component::SafePointer<juce::Component> owner(&owner_);
    const auto action = [owner](std::function<void()> run) {
        return [owner, run = std::move(run)] {
            if (owner != nullptr)
                run();
        };
    };
    juce::PopupMenu menu;
    menu.setLookAndFeel(&owner_.getLookAndFeel());
    menu.addItem("Duplicate", count < kMaxTracks, false, action([this, id] { duplicate(id); }));
    menu.addItem("Remove", action([this, id] { remove(id); }));
    menu.addSeparator();
    menu.addItem("Move left", index > 0, false, action([this, id] { moveBy(id, -1); }));
    menu.addItem("Move right", index + 1 < count, false, action([this, id] { moveBy(id, 1); }));
    menu.addSeparator();
    menu.addItem("Copy track", hasPart, false, action([this, id] { copyToClipboard(id); }));
    menu.addItem("Paste track", action([this, id] { pasteFromClipboard(id); }));
    menu.addSubMenu("Load an example", makeExampleMenu(id));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&target));
}

} // namespace octet
