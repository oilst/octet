// What the user can do with a track. The pads and the side panel use the same actions.
#pragma once
#include "plugin/PluginProcessor.h"
#include "ui/TrackView.h"
#include "ui/ValueControl.h"
#include <functional>

namespace octet {

class TrackActions {
public:
    using Param = SessionController::Param;

    TrackActions(PluginProcessor&, juce::Component& owner);

    std::uint64_t selected() const noexcept { return selected_; }
    void select(std::uint64_t id);
    /// Called after the selected track changed.
    std::function<void()> onSelectionChanged;
    /// Selects a track that exists, if the selected track is gone.
    void keepSelectionValid(const Session&);

    void addTrack();
    void duplicate(std::uint64_t id);
    void remove(std::uint64_t id);
    void undoRemove();
    void moveTo(std::uint64_t id, int index);
    void moveBy(std::uint64_t id, int places);

    void toggleStep(const TrackView&, int step);
    void setPrompt(std::uint64_t id, const juce::String&);
    void setMatchHarmony(std::uint64_t id, bool);
    void setAdapt(std::uint64_t id, bool);           // F4
    void setKeepComposition(std::uint64_t id, bool); // F4
    /// Writes a new version from the prompt (G1), or adapts the current one (F4). Without a provider, it
    /// calls onModelNeeded.
    void generate(std::uint64_t id);
    std::function<void()> onModelNeeded;
    /// Called before a generation, so that the session gets text that the user typed at the last moment.
    std::function<void()> onBeforeGenerate;
    void cancel(std::uint64_t id);
    /// The number and not the position, because a generation can add a version at any time (G9).
    void selectVersion(std::uint64_t id, int versionNumber);
    void copyToClipboard(std::uint64_t id);
    void pasteFromClipboard(std::uint64_t id);
    void loadExample(std::uint64_t id, int index);
    void loadPreset(std::uint64_t id, const Preset&); // F3
    /// The user wants to save a preset of the track. `proposal` is a free name, and `description` tells what
    /// the preset contains.
    std::function<void(Preset, juce::String proposal, juce::String description)> onPresetSave;

    // Host parameters.
    /// Tells the host when the user holds the control (K5). `track` is the view that the control shows. It
    /// must live longer than the control.
    void connectGesture(ValueControl&, const TrackView& track, Param kind);
    void setVolume(std::uint64_t id, double value);
    void setPan(std::uint64_t id, double value);
    void toggleMute(const TrackView&);
    void toggleSolo(const TrackView&);
    void setKnob(std::uint64_t id, int knob, double position); // locks the knob (K4)
    void resetKnob(std::uint64_t id, int knob);
    void setKnobLocked(std::uint64_t id, int knob, bool locked);

    void showTrackMenu(std::uint64_t id, juce::Component& target);
    /// Saves and loads presets and examples (F3).
    void showPresetMenu(std::uint64_t id, juce::Component& target);

    /// Opens a menu at the component. The tests replace it, because a menu is a window of the system.
    std::function<void(juce::PopupMenu&, juce::Component& target)> onShowMenu;

    static Param knobParam(int knob);

private:
    struct PresetTarget;

    /// The interface can close while a menu is open. The action then does nothing.
    std::function<void()> whileOpen(std::function<void()>) const;
    /// Reads the folder of the presets.
    juce::PopupMenu makePresetMenu(std::uint64_t id);
    juce::PopupMenu makeExampleMenu(std::uint64_t id, const std::string& backendId);
    juce::PopupMenu makeSaveMenu(std::uint64_t id, const PresetTarget&);
    juce::PopupMenu makeLoadMenu(std::uint64_t id, const PresetTarget&, PresetContent,
                                 const PresetStore::Listing&);
    /// The entry must have a preset.
    void addPresetItem(juce::PopupMenu&, std::uint64_t id, const PresetTarget&, const PresetStore::Entry&);
    /// The presets that are part of the program, in groups.
    juce::PopupMenu makeFactoryMenu(std::uint64_t id, const PresetTarget&);
    void savePreset(std::uint64_t id, PresetContent);
    template <typename Action> void edit(Action&&);
    template <typename Action> void editParameter(Action&&);
    template <typename Action> void editInGesture(const TrackView&, Param kind, Action&&);

    PluginProcessor& processor_;
    juce::Component& owner_;
    std::uint64_t selected_ = 0;
};

} // namespace octet
