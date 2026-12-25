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

struct TrackView {
    std::uint64_t id = 0;
    int slot = 0;
    juce::String title;
    juce::String prompt;
    double volume = 0.8;
    double pan = 0.0;
    bool mute = false;
    bool solo = false;
    bool hasPart = false;
    std::array<Knob, kKnobCount> knobs;
    std::vector<StepView> steps; // one entry for each step of the session loop
    int partSteps = 0;           // the part repeats after this number of steps
    juce::String state;          // for example "example v1" or "checking"
    juce::String message;
    bool failed = false;
    bool working = false;
    bool operator==(const TrackView&) const = default;

    bool isSameTrack(const TrackView& other) const { return id == other.id && slot == other.slot; }
    int number() const { return slot + 1; } // the same number as the host output and the parameters
};

struct VersionView {
    int index = 0; // position in Track::versions
    int number = 1;
    juce::String origin;
    juce::String details; // prompt, backend, provider and model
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

SessionView makeSessionView(const SessionController&, std::uint64_t selectedTrack);

} // namespace octet
