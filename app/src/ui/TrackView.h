// What the interface shows of a session. It is a copy, so that painting never needs the session lock.
#pragma once
#include "model/ModelConnection.h"
#include "octet/core/SessionController.h"
#include <array>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace octet {

struct StepView {
    float velocity = 0.0f; // 0 if no note starts in this step
    bool muted = false;
    bool operator==(const StepView&) const = default;
};

/// The step of the track that plays at this position of the song, or -1 if the transport is stopped. Each
/// track repeats its own length from beat 0 (T6).
int playingStep(double beat, int playedSteps);

/// What the Generate button of a track does.
enum class GenerateAction { connectModel, generate, generateAgain, adapt, adaptAgain };
juce::String name(GenerateAction);

/// What the button of the register "Explanation" does (F12). During the work, "Cancel" is in its place.
enum class ExplainAction { explain, connectModel, explainAgain, tryAgain };
juce::String name(ExplainAction);

/// What is on one knob page of a track (F7). Its button and its cell show it.
struct KnobPageView {
    int lockedKnobs = 0;
    int stepsWithValue = 0; // of the track, with a value for a knob of this knob page
    int valuesOfStep = 0;   // only on the page "Step": the knobs with a value for this step
    bool operator==(const KnobPageView&) const = default;

    bool hasValue() const { return stepsWithValue > 0 || valuesOfStep > 0; }
};
/// One entry for each entry of kKnobPages.
using KnobPageViews = std::array<KnobPageView, kKnobPages.size()>;

/// Only with the number of the locked knobs.
KnobPageViews makeKnobPageViews(const KnobList&);
/// The first of the four knobs that show with this knob page. A sound without knob pages always shows its
/// knobs 1 to 4.
int firstKnobOf(const KnobList&, KnobPage);

/// The audio file in the prompt of a track (F5). The path of the file is not in it.
struct AudioView {
    juce::String name;
    AudioMode mode = AudioMode::match;
    double duration = 0.0; // seconds, of the file. 0: not known yet, or GrooveLM cannot read the file
    double start = 0.0;    // seconds, of the clip in the file
    std::vector<float> overview; // the peaks of the file, 0..1
    bool isMeasuring = false;
    bool hasClip = false;     // a part of the file is ready, also after a problem with a different part
    juce::String problem;     // of the last measurement, or empty
    juce::String destination; // which data goes to whom at the next generation
    bool operator==(const AudioView&) const = default;
};

struct TrackView {
    std::uint64_t sessionNumber = 0; // of the controller: a different session can use the same ids
    std::uint64_t id = 0;
    int slot = 0;
    juce::String title;
    juce::String prompt;
    double volume = 0.8;
    double pan = 0.0;
    bool mute = false;
    bool solo = false;
    bool matchHarmony = true;      // F2
    bool canAdapt = false;         // F4: the checkbox is enabled
    bool isAdaptOn = false;        // F4: it is enabled and has a tick
    bool keepsComposition = false; // F4: the saved state, also while its checkbox is hidden
    std::optional<AudioView> audio; // F5
    bool hasPart = false;
    int version = 0; // TrackVersion::number, or 0: the track is empty
    KnobList knobs;
    KnobPageViews knobPages; // F7
    std::array<int, kKnobCount> stepsWithValue{}; // F6: for each knob, the steps with their own value
    int pages = 1;               // of 16 steps, up to the global length
    int playedSteps = 0;         // the track repeats after this number of steps
    std::vector<StepView> steps; // one entry for each step of all pages
    juce::String state;          // for example "example v1" or "checking"
    juce::String message;
    bool failed = false;
    bool working = false;
    GenerateAction generateAction = GenerateAction::connectModel;
    bool operator==(const TrackView&) const = default;

    /// If not, all drags and open value fields of the user belong to something else, and they end.
    bool isSameTrack(const TrackView& other) const {
        return sessionNumber == other.sessionNumber && id == other.id && slot == other.slot;
    }
    /// If not, a drag of a knob ends, because the same place can have a different knob.
    bool isSameVersion(const TrackView& other) const {
        return isSameTrack(other) && version == other.version;
    }
    /// If not, the track shows its knobs on one page: an old sound, or an empty track (F7).
    bool hasKnobPages() const { return hasPart && knobs.hasPages(); }
    int number() const { return slot + 1; } // the same number as the host output and the parameters
};

/// The tooltip at the title of a track: its prompt, and then its message (F14).
juce::String titleTooltip(const TrackView&);

/// The explanation of the version that plays (F12).
struct ExplanationView {
    bool hasPart = false;
    juce::String modules; // the line with the sound modules, or empty: GrooveLM cannot play the version
    juce::String soundDesign;
    juce::String composition;
    bool isOutdated = false;
    bool isWorking = false;
    int otherVersion = 0; // the number of the version that the model explains, if a different one plays
    juce::String problem; // of the last request, or empty
    ExplainAction action = ExplainAction::explain;
    bool operator==(const ExplanationView&) const = default;

    bool canExplain() const { return modules.isNotEmpty(); }
    bool hasText() const { return soundDesign.isNotEmpty(); }
};

struct VersionView {
    int number = 1; // of TrackVersion
    juce::String origin;
    juce::String writer;  // the provider and the model, or empty (M6)
    juce::String details; // title, backend and prompt
    bool current = false;
    bool playable = true; // false if the version belongs to a different backend
    bool operator==(const VersionView&) const = default;
};

/// One step of the selected track, with all that the user can edit (F6).
struct SequencerStep {
    std::vector<Note> notes; // with their sounding pitches (T5), ascending by pitch
    bool muted = false;
    StepSettings settings; // also without a setting: then it has only the number of the step
    bool operator==(const SequencerStep&) const = default;

    /// Something that a move of the step takes to a different step.
    bool hasContent() const { return !notes.empty() || muted || !settings.isEmpty(); }
};

/// The selected track for the step sequencer and the page "Step" (F6).
struct SequencerView {
    std::uint64_t sessionNumber = 0; // of the controller: a different session can use the same ids
    std::uint64_t trackId = 0; // 0: there is no track
    int slot = 0;
    int version = 0; // TrackVersion::number, or 0: the track is empty
    bool pitched = true;
    bool hasKnobPages = false; // F7
    Scale scale; // of the session, as the pitches of the notes
    int sessionBars = 4;
    int pages = 1; // of 16 steps, up to the global length
    int playedSteps = kStepsPerBar;
    bool canResetNotes = false;       // the user changed a note
    std::vector<SequencerStep> steps; // one entry for each step of all pages
    std::vector<int> drums;           // the pitches of a part without pitches, also after the last page
    bool operator==(const SequencerView&) const = default;

    bool isEmpty() const { return version == 0; }
    int trackNumber() const { return slot + 1; }
    PatternTarget target() const { return {trackId, version}; }
    /// If not, all drags, open value fields and choices of the user belong to something else, and they end.
    bool isSameVersion(const SequencerView& other) const {
        return sessionNumber == other.sessionNumber && trackId == other.trackId && version == other.version;
    }
};

struct SessionView {
    std::uint64_t sessionNumber = 0; // of the controller
    double tempo = 120.0;
    Scale scale;
    int bars = 4;
    std::string backendId;
    bool busy = false;
    bool canUndoRemove = false;
    bool hasModel = false; // a model can write a track now
    std::vector<TrackView> tracks;
    std::vector<VersionView> versions; // of the selected track, newest first
    juce::String code;                 // of the selected track
    ExplanationView explanation;       // of the selected track
    SequencerView sequencer;           // of the selected track

    const TrackView* find(std::uint64_t id) const;
};

SessionView makeSessionView(const SessionController&, std::uint64_t selectedTrack,
                            const ModelConnection::View&);

} // namespace octet
