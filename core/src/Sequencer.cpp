#include "octet/core/Sequencer.h"
#include "engine_timeline.h"
#include <algorithm>
#include <cmath>

namespace octet {
namespace {

constexpr double kStepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
constexpr double kLargestIndex = 1e15; // above this, a double cannot hold a fraction of a sample

bool isMuted(const Part& part, double start) {
    // The small number puts a start such as 0.7499999 in the step that the author meant.
    const int step = std::min(static_cast<int>(start * kStepsPerBeat + 1e-6), part.bars * kStepsPerBar - 1);
    return std::find(part.mutedSteps.begin(), part.mutedSteps.end(), step) != part.mutedSteps.end();
}

int sampleOffset(const BeatGrid& grid, const NoteWindow& window, double beat) noexcept {
    const auto first = static_cast<double>(window.firstIndex);
    const double last = first + window.numSamples - 1;
    const double guess = std::floor((beat - grid.origin) / grid.beatsPerSample - grid.phase + 0.5);
    auto index = static_cast<std::int64_t>(std::clamp(guess, first, last));
    // The division can round to the wrong side of an edge. The edges decide.
    if (beat < grid.edge(index))
        --index;
    else if (beat >= grid.edge(index + 1))
        ++index;
    return static_cast<int>(std::clamp<std::int64_t>(index - window.firstIndex, 0, window.numSamples - 1));
}

} // namespace

Pattern buildPattern(const Part& part, const Scale& sessionScale, int sessionBars) {
    Pattern pattern;
    pattern.loopBeats = static_cast<double>(std::max(sessionBars, 1) * kBeatsPerBar);
    const double partBeats = part.lengthInBeats();
    if (!(partBeats > 0.0))
        return pattern;

    const bool cut = partBeats > pattern.loopBeats;
    for (double offset = 0.0; offset < pattern.loopBeats; offset += partBeats) {
        for (const Note& note : part.notes) {
            const double beat = offset + note.start;
            if (!(note.start >= 0.0 && note.start < partBeats && beat < pattern.loopBeats))
                continue;
            if (isMuted(part, note.start))
                continue;
            Pattern::Event event;
            event.beat = beat;
            // A long note of a part that is cut must not overlap itself in each repeat of the loop.
            event.durationBeats = cut ? std::min(note.duration, pattern.loopBeats - beat) : note.duration;
            event.pitch = part.pitched ? remapNote(note.pitch, part.scale, sessionScale) : note.pitch;
            event.velocity = static_cast<float>(note.velocity);
            pattern.events.push_back(event);
        }
    }
    std::stable_sort(pattern.events.begin(), pattern.events.end(),
                     [](const auto& a, const auto& b) { return a.beat < b.beat; });
    return pattern;
}

void collectWindow(const Pattern& pattern, const BeatGrid& grid, const NoteWindow& window, int firstSample,
                   std::vector<NoteEvent>& out) noexcept {
    const auto& events = pattern.events;
    const double loop = pattern.loopBeats;
    if (window.numSamples <= 0 || events.empty() || !(loop > events.front().beat))
        return;
    if (!(window.toBeat > window.fromBeat) || !(window.toBeat / loop < kLargestIndex))
        return;

    // One repeat too early is safe, because the first event is searched. One too late loses notes.
    double repeat = std::max(0.0, std::floor(window.fromBeat / loop) - 1.0);
    for (; repeat * loop < window.toBeat; repeat += 1.0) {
        const double start = repeat * loop;
        auto event = std::partition_point(events.begin(), events.end(),
                                          [&](const auto& e) { return start + e.beat < window.fromBeat; });
        for (; event != events.end() && event->beat < loop; ++event) {
            const double beat = start + event->beat;
            if (beat >= window.toBeat)
                return;
            if (out.size() == out.capacity())
                return;
            NoteEvent note;
            note.sampleOffset = firstSample + sampleOffset(grid, window, beat);
            note.pitch = event->pitch;
            note.velocity = event->velocity;
            note.durationSeconds = event->durationBeats * 60.0 / window.tempo;
            out.push_back(note);
        }
    }
}

void collectNotes(const Pattern& pattern, double startBeat, double beatsPerSample, double tempo,
                  int firstSample, int numSamples, std::vector<NoteEvent>& out) noexcept {
    const double startSample = startBeat / beatsPerSample;
    if (numSamples <= 0 || !(beatsPerSample > 0.0) || !(tempo > 0.0) ||
        !(std::abs(startSample) < kLargestIndex))
        return;

    // The start of an adjacent block has a rounding error. We round the start to eighths of a sample, so both
    // blocks get exactly the same grid. The offset keeps usual fractions (1/2, 1/16) away from a rounding
    // limit.
    constexpr double kParts = 8.0;
    constexpr double kOffset = 0.5371;
    const double rounded = std::floor(startSample * kParts + kOffset);
    const double whole = std::floor(rounded / kParts);

    BeatGrid grid;
    grid.beatsPerSample = beatsPerSample;
    grid.phase = rounded / kParts - whole;
    NoteWindow window;
    window.firstIndex = static_cast<std::int64_t>(whole);
    window.numSamples = numSamples;
    window.fromBeat = grid.edge(window.firstIndex);
    window.toBeat = grid.edge(window.firstIndex + numSamples);
    window.tempo = tempo;
    collectWindow(pattern, grid, window, firstSample, out);
}

} // namespace octet
