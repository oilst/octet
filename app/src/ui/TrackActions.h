// What the user can do with a track. The pads and the side panel use the same actions.
#pragma once
#include "plugin/PluginProcessor.h"
#include "ui/TrackView.h"
#include "ui/UploadQuestion.h"
#include "ui/ValueControl.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>

namespace octet {

class TrackActions {
public:
    using Param = SessionController::Param;

    TrackActions(PluginProcessor&, juce::Component& owner);

    std::uint64_t selected() const noexcept { return selected_; }
    void select(std::uint64_t id);
    /// Called after the selected track changed.
    std::function<void()> onSelectionChanged;
    /// Selects a track that exists, if the selected track is gone. Ends the selection of a step that the
    /// current version does not have, and forgets the step and the last pitches of a different session.
    void keepSelectionValid(const SessionController&);

    /// The step that the user edits, from 0, or -1. A different track ends the selection (F6).
    int selectedStep() const noexcept { return selectedStep_; }
    void selectStep(int step); // of the selected track. -1 ends the selection
    /// Called after the selected step changed, also because of a different track.
    std::function<void()> onStepSelected;

    /// The knob page that the pad and the side panel show for this track. It belongs to the window: the
    /// session and the host do not know it (F7, H6).
    KnobPage knobPage(std::uint64_t id) const;
    void selectKnobPage(std::uint64_t id, KnobPage);
    /// Called directly after the change, so that the next event of the mouse or a key acts on the knobs that
    /// the user sees.
    std::function<void(std::uint64_t id)> onKnobPageChanged;

    void addTrack();
    void duplicate(std::uint64_t id);
    void remove(std::uint64_t id);
    void undoRemove();
    void moveTo(std::uint64_t id, int index);
    void moveBy(std::uint64_t id, int places);

    void toggleStep(const TrackView&, int step);

    // --- the step sequencer (F6) ---
    /// Changes the version that the view shows. It is one change for undo(), and all changes with the same
    /// `gesture` number are also one change. A problem goes to the notice bar. False: nothing changed.
    bool editPattern(const SequencerView&, std::uint64_t gesture, const PatternAction&);
    /// A new number for a drag or for a typed value.
    static std::uint64_t newGesture() noexcept;
    /// Selects the step. An empty step gets a note, and the step that was selected before gets a mute or
    /// loses it. A step after the end of the track does not change.
    void clickStep(const SequencerView&, int step);
    /// Moves the notes, the mute and the settings to a different step, and selects this step. Two steps with
    /// content exchange their places. A step after the end is not a target.
    void moveStep(const SequencerView&, int from, int to);
    void removeNotes(const SequencerView&, int step);
    /// Copies the content of the step for pasteStep(). The copy belongs to this window, and it stays after a
    /// change of the track, the version or the session.
    void copyStep(const SequencerView&, int step);
    /// Replaces the content of the step with the copy, and selects the step. Without a copy, nothing occurs.
    /// A step after the end is not a target. False: the step is not pasted.
    bool pasteStep(const SequencerView&, int step);
    /// Tells a screen reader what occurred. The tests replace it, because it needs a running screen reader.
    std::function<void(const juce::String&)> onAnnounce;
    /// Tells a screen reader that the component with the focus has a new name. The tests replace it also.
    std::function<void(juce::Component&)> onNewTitle;
    void resetNotes(const SequencerView&);
    /// Adds a note with this sounding pitch, or removes all notes of the step with it.
    void togglePitch(const SequencerView&, int step, int pitch);
    /// False: nothing changed.
    bool setSteps(const SequencerView&, int steps, std::uint64_t gesture);
    void setPages(const SequencerView&, int pages);
    /// The pitch for a new note in the step: the last one that the user set in this track, or a pitch that
    /// fits (proposePitch).
    int newPitch(const SequencerView&, const PatternData&, int step) const;
    /// The user set this pitch. It is a sounding pitch.
    void rememberPitch(const SequencerView&, int pitch);

    /// Takes back the last change of the session, or does it again, and selects the track that changed.
    /// False: there is no such change.
    bool undo();
    bool redo();
    void setPrompt(std::uint64_t id, const juce::String&);
    void setMatchHarmony(std::uint64_t id, bool);
    void setAdapt(std::uint64_t id, bool);           // F4
    void setKeepComposition(std::uint64_t id, bool); // F4
    /// Writes a new version from the prompt (G1), or adapts the current one (F4). Without a provider, it
    /// calls onModelNeeded. Before the first upload of audio, it asks the user (F5). While this question is
    /// open, it does nothing.
    void generate(std::uint64_t id);
    std::function<void()> onModelNeeded;
    /// Called before a generation, so that the session gets text that the user typed at the last moment, and
    /// the last start of the audio clip.
    std::function<void()> onBeforeGenerate;
    void cancel(std::uint64_t id);

    // --- the explanation (F12) ---
    /// Without a provider, it calls onModelNeeded.
    void explain(std::uint64_t id);
    void cancelExplanation(std::uint64_t id);
    /// The register of the side panel that is open for all tracks: "Code" or "Explanation".
    bool isCodeShown() const;
    void setCodeShown(bool);

    // --- the audio file in the prompt (F5) ---
    /// Lets the user select an audio file for the prompt of the track.
    void loadAudio(std::uint64_t id);
    /// Asks for an audio file, and calls `onFile` with it. Without a file, `onFile` gets no call. The tests
    /// replace it, because the dialog is a window of the system.
    std::function<void(std::function<void(const juce::File&)> onFile)> onChooseAudio;
    /// `track` is the view in which the user moved the start.
    void setAudioStart(const TrackView& track, double seconds);
    void setAudioMode(std::uint64_t id, AudioMode);
    void removeAudio(std::uint64_t id);
    /// Shows the question before the first upload with this text. `onAnswer` gets one call at most.
    std::function<void(const juce::String& text, std::function<void(UploadAnswer)> onAnswer)>
        onUploadQuestion;
    /// True if the question is open and its track or its session is gone. The question must then close.
    bool isQuestionOutOfDate(const SessionController&) const;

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
    /// The same for a control that can show different parameters. `kind` gives the one at the start of the
    /// gesture, and the gesture ends on it.
    void connectGesture(ValueControl&, const TrackView& track, std::function<Param()> kind);
    void setVolume(std::uint64_t id, double value);
    void setPan(std::uint64_t id, double value);
    void toggleMute(const TrackView&);
    void toggleSolo(const TrackView&);
    // `track` is the view that the control shows. If a different version plays in the meantime, nothing
    // occurs, because the same place can have a different knob (F7).
    void setKnob(const TrackView& track, int knob, double position); // locks the knob (K4)
    void resetKnob(const TrackView& track, int knob);
    void setKnobLocked(const TrackView& track, int knob, bool locked);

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
    /// For the controls that the user moves, and for the prompt. The view can still show the session from
    /// before a state of the host, and then the edit does nothing.
    template <typename Action> void editValue(Action&&);
    /// For a knob of the version that the view shows. False: a different version plays, and nothing changed.
    template <typename Action> bool editKnob(const TrackView&, Action&&);
    /// For the audio file. It is not in the session, so the host hears nothing (H6).
    template <typename Action> void editAudio(Action&&);
    bool mustAskBeforeUpload(std::uint64_t id, const ModelConnection::View&);
    void askBeforeUpload(std::uint64_t id, const ModelConnection::View&);
    void generateNow(std::uint64_t id);
    template <typename Action> void editInGesture(const TrackView&, Param kind, Action&&);

    using VersionAction = std::function<PatternResult(PatternData&, const Part&, const Scale& sessionScale)>;
    /// editPattern() with an action that also reads the rest of the part.
    bool editVersion(const SequencerView&, std::uint64_t gesture, const VersionAction&);

    void forgetStepProblem();
    using HistoryStep = std::optional<std::uint64_t> (SessionController::*)();
    bool useHistory(bool (SessionController::*canDo)() const, HistoryStep);

    /// A pitch means something else for a different kind of notes, and it moves with the scale (T5).
    struct SetPitch {
        int pitch = 0;
        bool pitched = true;
        Scale scale;
    };

    PluginProcessor& processor_;
    juce::Component& owner_;
    std::uint64_t selected_ = 0;
    int selectedStep_ = -1;
    std::map<std::uint64_t, KnobPage> knobPages_; // for each track id. Without an entry: Texture
    std::uint64_t sessionNumber_ = 0; // of the session that the interface shows
    std::map<std::uint64_t, SetPitch> lastPitches_; // for each track of this session
    std::optional<StepCopy> copiedStep_;
    std::unique_ptr<juce::FileChooser> audioChooser_; // closes its dialog in the destructor
    struct AskedTrack {
        std::uint64_t session = 0;
        std::uint64_t id = 0;
        bool isIn(const SessionController&) const;
    };
    std::optional<AskedTrack> askedTrack_; // onUploadQuestion has no answer yet
    juce::String stepProblem_;             // the last text of editVersion() in the notice bar
};

} // namespace octet
