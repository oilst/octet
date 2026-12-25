// What the interface shows of a session. It is a copy, so that painting never needs the session lock.
#pragma once
#include "octet/core/SessionController.h"
#include <array>
#include <juce_core/juce_core.h>
#include <vector>

namespace octet {

struct StepView {
    float velocity = 0.0f; // 0 if no note starts in this step
    bool muted = false;
    bool operator==(const StepView&) const = default;
};

/// What the Generate button of a track does.
enum class GenerateAction { connectModel, generate, generateAgain, adapt, adaptAgain };
juce::String name(GenerateAction);

struct TrackView {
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
    bool hasPart = false;
    std::array<Knob, kKnobCount> knobs;
    int pages = 1;               // of 16 steps, up to the global length
    int playedSteps = 0;         // the track repeats after this number of steps
    std::vector<StepView> steps; // one entry for each step of all pages
    juce::String state;          // for example "example v1" or "checking"
    juce::String message;
    bool failed = false;
    bool working = false;
    GenerateAction generateAction = GenerateAction::connectModel;
    bool operator==(const TrackView&) const = default;

    bool isSameTrack(const TrackView& other) const { return id == other.id && slot == other.slot; }
    int number() const { return slot + 1; } // the same number as the host output and the parameters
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

struct SessionView {
    double tempo = 120.0;
    Scale scale;
    int bars = 4;
    std::string backendId;
    bool busy = false;
    bool canUndoRemove = false;
    std::vector<TrackView> tracks;
    std::vector<VersionView> versions; // of the selected track, newest first
    juce::String code;                 // of the selected track

    const TrackView* find(std::uint64_t id) const;
};

SessionView makeSessionView(const SessionController&, std::uint64_t selectedTrack, bool hasModel);

} // namespace octet
