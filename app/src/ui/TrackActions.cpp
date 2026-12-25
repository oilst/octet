#include "ui/TrackActions.h"
#include "plugin/FactoryPresets.h"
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
}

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
    auto text = entry.name + (hasDrums(preset) ? " (drums)" : "");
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
        addDisabledItem(menu, "Octet shows only the first " +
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
