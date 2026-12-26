#include "octet/core/Sequencer.h"
#include "engine_timeline.h"
#include <algorithm>
#include <cmath>

namespace octet {
namespace {

constexpr double kBeatsPerStep = static_cast<double>(kBeatsPerBar) / kStepsPerBar;
constexpr double kLowestHitVelocity = 0.02; // of a retrig with a fade
constexpr double kLargestIndex = 1e15; // above this, a double cannot hold a fraction of a sample
constexpr std::int16_t kNoRule = -1;
/// A ratio has 8 cycles at most, so a step with a ratio is active at least one time in them.
constexpr std::size_t kMaxCyclesBack = kMaxRatioCycles;

double shiftBeats(const StepSettings* settings) {
    return settings != nullptr ? settings->shift * kBeatsPerStep : 0.0;
}

struct PlayingNote {
    Note note; // with its start before the shift
    int step = 0;
    const StepSettings* settings = nullptr; // of its step, or null
    double shiftedStart() const { return note.start + shiftBeats(settings); }
};

/// A place in the pass of a track. See Pattern::Event::cycleOffset.
struct Place {
    double beat = 0.0;
    std::int8_t cycleOffset = 0;
};

/// A shift moves a note by half a step at most, so it can cross only one end of the track.
Place placeInCycle(double beat, double cycleBeats) {
    if (beat < 0.0)
        return beat + cycleBeats < cycleBeats ? Place{beat + cycleBeats, 1} : Place{}; // a rounding error
    if (beat >= cycleBeats)
        return {beat - cycleBeats, -1};
    return {beat, 0};
}

bool isMuted(const Part& part, int step) {
    return std::find(part.mutedSteps.begin(), part.mutedSteps.end(), step) != part.mutedSteps.end();
}

/// The notes of one cycle that play, ascending by start. Playback and the requests to a model use this list,
/// so that they cannot disagree.
std::vector<PlayingNote> notesThatPlay(const Part& part, const Scale& sessionScale, int numSteps) {
    const double cycleBeats = numSteps * kBeatsPerStep;
    const bool hasHiddenNote = std::any_of(part.notes.begin(), part.notes.end(),
                                           [&](const Note& note) { return stepOf(part, note) >= numSteps; });
    // A long note of a part that ends early must not overlap itself in each cycle.
    const bool endsEarly = numSteps < part.bars * kStepsPerBar || hasHiddenNote;
    std::vector<PlayingNote> notes;
    for (Note note : part.notes) {
        const int step = stepOf(part, note);
        if (step < 0 || step >= numSteps || isMuted(part, step))
            continue;
        if (endsEarly)
            note.duration = std::min(note.duration, cycleBeats - note.start);
        if (part.pitched)
            note.pitch = remapNote(note.pitch, part.scale, sessionScale);
        notes.push_back({note, step, findSettings(part.stepSettings, step)});
    }
    std::stable_sort(notes.begin(), notes.end(), [](const PlayingNote& a, const PlayingNote& b) {
        return a.note.start < b.note.start;
    });
    return notes;
}

/// The number of hits of a note, with the first one.
int hitsOf(const PlayingNote& playing) {
    const StepSettings* settings = playing.settings;
    return settings != nullptr && settings->retrig ? countHits(*settings->retrig) : 1;
}

/// The index of the condition of a step in Pattern::rules, or kNoRule.
std::int16_t ruleOf(Pattern& pattern, const StepSettings* settings) {
    if (settings == nullptr || !settings->condition)
        return kNoRule;
    auto& rules = pattern.rules;
    const auto found = std::find_if(rules.begin(), rules.end(),
                                    [&](const Pattern::Rule& rule) { return rule.step == settings->step; });
    const auto index = static_cast<std::int16_t>(found - rules.begin());
    if (found == rules.end())
        rules.push_back({settings->step, *settings->condition});
    return index;
}

/// Adds the hit number `hit` of a note, for a beat that placeInCycle() did not move yet.
void addEvent(Pattern& pattern, const PlayingNote& playing, int hit, double beat) {
    double duration = playing.note.duration;
    double velocity = playing.note.velocity;
    if (const int numHits = hitsOf(playing); numHits > 1) {
        const Retrig& retrig = *playing.settings->retrig;
        const double x = static_cast<double>(hit) / (numHits - 1);
        velocity *= retrig.fade < 0.0 ? 1.0 + retrig.fade * x : 1.0 - retrig.fade * (1.0 - x);
        velocity = std::max(velocity, kLowestHitVelocity);
        duration = std::min(duration, intervalSteps(retrig.rate) * kBeatsPerStep);
    }
    const Place place = placeInCycle(beat, pattern.loopBeats);
    pattern.events.push_back({place.beat, duration, playing.note.pitch, static_cast<float>(velocity),
                              ruleOf(pattern, playing.settings), place.cycleOffset});
}

/// Adds the hits after the first one. They stop at the end of the track.
void addRepeats(Pattern& pattern, const PlayingNote& playing) {
    const int numHits = hitsOf(playing);
    if (numHits == 1)
        return;
    const double interval = intervalSteps(playing.settings->retrig->rate) * kBeatsPerStep;
    for (int hit = 1; hit < numHits; ++hit) {
        const double beat = playing.shiftedStart() + hit * interval;
        // The small number removes the rounding error of the triplets.
        const bool isAfterEnd = beat >= pattern.loopBeats - 1e-6 * kBeatsPerStep;
        if (isAfterEnd || pattern.events.size() >= static_cast<std::size_t>(kMaxPatternEvents))
            return;
        addEvent(pattern, playing, hit, beat);
    }
}

StepValues valuesOf(const StepSettings* settings) {
    StepValues result;
    for (std::size_t i = 0; settings != nullptr && i < kKnobCount; ++i)
        if (settings->values[i]) {
            result.value[i] = *settings->values[i];
            result.mask |= static_cast<std::uint16_t>(1U << i);
        }
    return result;
}

/// Adds a change for each step that can be active. `notes` has the notes that play, ascending by start.
void addChanges(Pattern& pattern, const Part& part, const std::vector<PlayingNote>& notes, int numSteps) {
    const bool hasValues =
        std::any_of(part.stepSettings.begin(), part.stepSettings.end(), [&](const StepSettings& settings) {
            return settings.step < numSteps && settings.hasValue() && !isMuted(part, settings.step);
        });
    if (!hasValues)
        return;
    auto note = notes.begin();
    for (int step = 0; step < numSteps; ++step) {
        const StepSettings* settings = findSettings(part.stepSettings, step);
        note = std::find_if(note, notes.end(), [&](const PlayingNote& n) { return n.step >= step; });
        const bool hasNote = note != notes.end() && note->step == step;
        const bool hasValue = settings != nullptr && settings->hasValue() && !isMuted(part, step);
        if (!hasNote && !hasValue)
            continue;
        // The first note of a step can start a very small time before the step, see stepOf().
        const double start = step * kBeatsPerStep;
        const double first = hasNote ? std::min(start, note->note.start) : start;
        const Place place = placeInCycle(first + shiftBeats(settings), pattern.loopBeats);
        pattern.changes.push_back(
            {place.beat, valuesOf(settings), ruleOf(pattern, settings), place.cycleOffset});
    }
    std::stable_sort(pattern.changes.begin(), pattern.changes.end(), [](const auto& a, const auto& b) {
        return a.beat != b.beat ? a.beat < b.beat : a.cycleOffset < b.cycleOffset;
    });
}

/// `Item` is an event or a change. No cycle is before the first one.
template <typename Item> bool isActive(const Pattern& pattern, const Item& item, double pass) noexcept {
    const auto cycle = static_cast<std::int64_t>(pass) + item.cycleOffset;
    if (cycle < 0 || item.rule < 0)
        return cycle >= 0;
    const Pattern::Rule& rule = pattern.rules[static_cast<std::size_t>(item.rule)];
    return isTrue(rule.condition, pattern.trackId, rule.step, cycle);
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

/// Gives each item of the window with its beat in the song and the number of its pass. It stops if `use`
/// returns false.
template <typename Item, typename Use>
void forEachIn(const NoteWindow& window, const std::vector<Item>& items, double loop,
               const Use& use) noexcept {
    if (items.empty() || !(loop > items.front().beat) || !(window.toBeat / loop < kLargestIndex))
        return;
    // One repeat too early is safe, because the first item is searched. One too late loses items.
    double repeat = std::max(0.0, std::floor(window.fromBeat / loop) - 1.0);
    for (; repeat * loop < window.toBeat; repeat += 1.0) {
        const double start = repeat * loop;
        auto item = std::partition_point(items.begin(), items.end(),
                                         [&](const Item& i) { return start + i.beat < window.fromBeat; });
        for (; item != items.end() && item->beat < loop; ++item) {
            const double beat = start + item->beat;
            if (beat >= window.toBeat || !use(*item, beat, repeat))
                return;
        }
    }
}

bool isUsable(const NoteWindow& window) noexcept {
    return window.numSamples > 0 && window.toBeat > window.fromBeat;
}

void collectEvents(const Pattern& pattern, const BeatGrid& grid, const NoteWindow& window, int firstSample,
                   std::vector<NoteEvent>& out) noexcept {
    if (!isUsable(window))
        return;
    forEachIn(window, pattern.events, pattern.loopBeats,
              [&](const Pattern::Event& event, double beat, double pass) {
                  if (!isActive(pattern, event, pass))
                      return true;
                  if (out.size() == out.capacity())
                      return false;
                  NoteEvent note;
                  note.sampleOffset = firstSample + sampleOffset(grid, window, beat);
                  note.pitch = event.pitch;
                  note.velocity = event.velocity;
                  note.durationSeconds = event.durationBeats * 60.0 / window.tempo;
                  out.push_back(note);
                  return true;
              });
}

/// An event at each change, also if its step is not active. Its values come from stepValuesAt(), so playback
/// and a jump always agree.
void collectChanges(const Pattern& pattern, const BeatGrid& grid, const NoteWindow& window, int firstSample,
                    std::vector<StepValueEvent>& out) noexcept {
    if (!isUsable(window) || pattern.changes.empty())
        return;
    const auto add = [&](double beat) {
        if (out.size() == out.capacity())
            return false;
        out.push_back({firstSample + sampleOffset(grid, window, beat), stepValuesAt(pattern, beat)});
        return true;
    };
    // A negative shift can put the first change before beat 0. It then acts from beat 0.
    if (window.fromBeat < 0.0 && window.toBeat > 0.0 && !add(0.0))
        return;
    forEachIn(window, pattern.changes, pattern.loopBeats,
              [&](const Pattern::Change&, double beat, double) { return add(beat); });
}

} // namespace

Pattern buildPattern(const Part& part, const Scale& sessionScale, int sessionBars, std::uint64_t trackId) {
    const int numSteps = playedSteps(part, sessionBars);
    Pattern pattern;
    pattern.loopBeats = numSteps * kBeatsPerStep;
    pattern.trackId = trackId;
    std::vector<PlayingNote> notes = notesThatPlay(part, sessionScale, numSteps);
    notes.resize(std::min(notes.size(), static_cast<std::size_t>(kMaxPatternEvents)));
    // At the limit, a repeat is less important than a note.
    for (const PlayingNote& playing : notes) {
        addEvent(pattern, playing, 0, playing.shiftedStart());
        pattern.hasEarlyNotes = pattern.hasEarlyNotes || shiftBeats(playing.settings) < 0.0;
    }
    for (const PlayingNote& playing : notes)
        addRepeats(pattern, playing);
    std::stable_sort(pattern.events.begin(), pattern.events.end(),
                     [](const auto& a, const auto& b) { return a.beat < b.beat; });
    addChanges(pattern, part, notes, numSteps);
    return pattern;
}

bool isTrue(const StepCondition& condition, std::uint64_t trackId, int step, std::int64_t cycle) noexcept {
    bool result = false;
    switch (condition.kind) {
    case StepCondition::Kind::probability: {
        // A fixed function and not a generator with a state. It must never change, because old sessions must
        // sound the same.
        std::uint64_t x = trackId * 0x9E3779B97F4A7C15U +
                          static_cast<std::uint64_t>(step) * 0xBF58476D1CE4E5B9U +
                          static_cast<std::uint64_t>(cycle) * 0x94D049BB133111EBU;
        x = (x ^ x >> 30U) * 0xBF58476D1CE4E5B9U;
        x = (x ^ x >> 27U) * 0x94D049BB133111EBU;
        x = x ^ x >> 31U;
        result = static_cast<int>((x >> 32U) * 100U >> 32U) < condition.percent; // 0..99
        break;
    }
    case StepCondition::Kind::ratio:
        result = condition.b > 0 && cycle % condition.b == condition.a - 1;
        break;
    case StepCondition::Kind::first:
        result = cycle == 0;
        break;
    }
    return result != condition.inverted;
}

StepValues stepValuesAt(const Pattern& pattern, double beat) noexcept {
    const auto& changes = pattern.changes;
    const double loop = pattern.loopBeats;
    if (changes.empty() || !(loop > 0.0) || !(beat >= 0.0) || !(beat / loop < kLargestIndex))
        return {};
    // The first change can belong to the pass before beat 0, because of its shift.
    constexpr double kFirstPass = -1.0;
    auto next = changes.begin(); // the one after the last change at or before the beat
    // The division can round, so the search starts one pass later.
    double pass = std::floor(beat / loop) + 1.0;
    for (; pass >= kFirstPass; pass -= 1.0) {
        next = std::partition_point(changes.begin(), changes.end(), [&](const Pattern::Change& change) {
            return pass * loop + change.beat <= beat;
        });
        if (next != changes.begin())
            break;
    }
    for (std::size_t left = kMaxCyclesBack * changes.size(); left > 0 && pass >= kFirstPass; --left) {
        --next;
        if (isActive(pattern, *next, pass))
            return next->values;
        if (next == changes.begin()) {
            next = changes.end();
            pass -= 1.0;
        }
    }
    return {};
}

NoteCycle makeNoteCycle(const Part& part, const Scale& sessionScale, int sessionBars) {
    const int numSteps = playedSteps(part, sessionBars);
    NoteCycle cycle;
    cycle.lengthBeats = numSteps * kBeatsPerStep;
    for (const PlayingNote& playing : notesThatPlay(part, sessionScale, numSteps)) {
        cycle.notes.push_back(playing.note);
        cycle.notes.back().start = placeInCycle(playing.shiftedStart(), cycle.lengthBeats).beat;
    }
    std::stable_sort(cycle.notes.begin(), cycle.notes.end(),
                     [](const Note& a, const Note& b) { return a.start < b.start; });
    return cycle;
}

void collectWindow(const Pattern& pattern, const BeatGrid& grid, const NoteWindow& window, int firstSample,
                   std::vector<NoteEvent>& notes, std::vector<StepValueEvent>& values) noexcept {
    collectEvents(pattern, grid, window, firstSample, notes);
    collectChanges(pattern, grid, window, firstSample, values);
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
    collectEvents(pattern, grid, window, firstSample, out);
}

} // namespace octet
