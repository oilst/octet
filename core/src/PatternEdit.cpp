#include "octet/core/PatternEdit.h"
#include "octet/core/Sequencer.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace octet {
namespace {

constexpr double kBeatsPerStep = static_cast<double>(kBeatsPerBar) / kStepsPerBar;
constexpr double kStepEdge = 1e-6;             // see moveNote()
constexpr double kSameStart = 2.0 * kStepEdge; // less than one sample, so nobody can hear it
constexpr double kNewVelocity = 0.8;
constexpr int kLowestNewRoot = 48;
constexpr int kKick = 36;
constexpr const char* kTooManyNotes =
    "A track can have 400 notes at most. Remove a note, then add the new one.";
constexpr const char* kTooManyHits =
    "This retrig gives too many notes. Use a slower rate or a shorter length.";
constexpr const char* kOtherKindOfNotes =
    "This step does not fit here. One track plays pitches, and the other one plays drums.";
constexpr const char* kNoKnobValues =
    "The step is pasted without its knob values, because this track has different knobs.";
constexpr const char* kSomeKnobValues =
    "The step is pasted, but some knob values are missing, because this track has different knobs.";

/// Calls `change` with a copy of the data. The copy replaces the data only if it is different.
template <typename Change> PatternResult apply(PatternData& data, const Change& change) {
    PatternData copy = data;
    change(copy);
    if (copy == data)
        return {};
    data = std::move(copy);
    return {true, {}};
}

bool hasStep(const PatternData& data, int step) {
    return step >= 0 && step < data.bars * kStepsPerBar;
}

int limitPitch(int pitch) {
    return std::clamp(pitch, 0, 127);
}

int soundingPitch(const PatternData& data, const Note& note, const Scale& sessionScale) {
    return data.pitched ? remapNote(note.pitch, data.scale, sessionScale) : note.pitch;
}

/// All notes move to the scale of the session, so that a new pitch can go beside them. The sound does not
/// change. There is no way back from a sounding pitch to the old scale, because remapNote() has no inverse.
void moveToScale(PatternData& data, const Scale& sessionScale) {
    if (!data.pitched || data.scale == sessionScale)
        return;
    for (Note& note : data.notes)
        note.pitch = soundingPitch(data, note, sessionScale);
    data.scale = sessionScale;
}

/// The first note that sounds like this.
std::vector<Note>::iterator findNote(PatternData& data, const Note& wanted, const Scale& sessionScale) {
    return std::find_if(data.notes.begin(), data.notes.end(), [&](Note note) {
        note.pitch = soundingPitch(data, note, sessionScale);
        return note == wanted;
    });
}

void sortNotes(std::vector<Note>& notes) {
    std::stable_sort(notes.begin(), notes.end(),
                     [](const Note& a, const Note& b) { return a.start < b.start; });
}

/// The note at the same place inside a different step.
Note moveNote(Note note, int fromStep, int toStep, int bars) {
    note.start = std::max(0.0, note.start + (toStep - fromStep) * kBeatsPerStep);
    // A note at the edge of its step can get into the step beside the correct one, see stepOf().
    if (stepOf(bars, note) != toStep)
        note.start = std::clamp(note.start, toStep * kBeatsPerStep, (toStep + 1) * kBeatsPerStep - kStepEdge);
    return note;
}

/// Changes the entry of the step. An entry without a setting does not stay in the list.
template <typename Change> PatternResult changeSettings(PatternData& data, int step, const Change& change) {
    if (!hasStep(data, step))
        return {};
    return apply(data, [&](PatternData& copy) {
        auto& list = copy.stepSettings;
        auto place = std::lower_bound(list.begin(), list.end(), step,
                                      [](const StepSettings& entry, int s) { return entry.step < s; });
        if (place == list.end() || place->step != step) {
            place = list.insert(place, StepSettings{});
            place->step = step;
        }
        change(*place);
        if (place->isEmpty())
            list.erase(place);
    });
}

/// A part from a file can already have more events. The user can then still make them fewer.
bool hasTooManyEvents(const PatternData& before, const PatternData& after) {
    const int events = countEvents(after);
    return events > kMaxPatternEvents && events > countEvents(before);
}

int pageOf(int step) {
    return step / kStepsPerBar;
}

bool isPageEmpty(const PatternData& data, int page) {
    return std::none_of(data.notes.begin(), data.notes.end(),
                        [&](const Note& note) { return pageOf(stepOf(data.bars, note)) == page; }) &&
           std::none_of(data.mutedSteps.begin(), data.mutedSteps.end(),
                        [&](int step) { return pageOf(step) == page; }) &&
           std::none_of(data.stepSettings.begin(), data.stepSettings.end(),
                        [&](const StepSettings& entry) { return pageOf(entry.step) == page; });
}

/// Adds the notes, the mutes and the settings of the page `from` of `source` to the empty page `to`.
void copyPage(PatternData& data, const PatternData& source, int from, int to) {
    const int distance = (to - from) * kStepsPerBar;
    for (const Note& note : source.notes)
        if (const int step = stepOf(source.bars, note); pageOf(step) == from)
            data.notes.push_back(moveNote(note, step, step + distance, data.bars));
    for (const int step : source.mutedSteps)
        if (pageOf(step) == from)
            data.mutedSteps.push_back(step + distance);
    for (StepSettings entry : source.stepSettings)
        if (pageOf(entry.step) == from) {
            entry.step += distance;
            data.stepSettings.push_back(entry);
        }
    sortNotes(data.notes);
    std::sort(data.mutedSteps.begin(), data.mutedSteps.end());
    std::sort(data.stepSettings.begin(), data.stepSettings.end(),
              [](const StepSettings& a, const StepSettings& b) { return a.step < b.step; });
}

/// For example "Pages 3 and 4 stay empty, because ...". The user counts the pages from 1.
std::string describeEmptyPages(const std::vector<int>& pages) {
    if (pages.empty())
        return {};
    std::string text = pages.size() == 1 ? "Page " : "Pages ";
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (i > 0)
            text += i + 1 == pages.size() ? " and " : ", ";
        text += std::to_string(pages[i] + 1);
    }
    return text + (pages.size() == 1 ? " stays" : " stay") +
           " empty, because the track would have too many notes.";
}

/// Changes the number of pages. Each note stays in its step: the limit of stepOf() for a note at the end of
/// the last page moves.
void changeBars(PatternData& data, int bars) {
    for (Note& note : data.notes) {
        const int step = stepOf(data.bars, note);
        if (stepOf(bars, note) != step)
            note = moveNote(note, step, step, bars);
    }
    sortNotes(data.notes);
    data.bars = bars;
}

/// The notes of the step, with their pitches in the scale of the part.
std::vector<Note> notesOf(const PatternData& data, int step) {
    std::vector<Note> notes;
    std::copy_if(data.notes.begin(), data.notes.end(), std::back_inserter(notes),
                 [&](const Note& note) { return stepOf(data.bars, note) == step; });
    return notes;
}

/// The order of the notes in a chord is not important. moveNote() can change a start a little, so a note that
/// goes to a different step and back does not have exactly its old start.
bool haveSameSound(const std::vector<Note>& a, const std::vector<Note>& b) {
    return std::is_permutation(a.begin(), a.end(), b.begin(), b.end(), [](const Note& x, const Note& y) {
        return x.pitch == y.pitch && x.duration == y.duration && x.velocity == y.velocity &&
               std::abs(x.start - y.start) < kSameStart;
    });
}

/// Equal notes stay as they are. The part then also keeps its scale, so nothing changes.
void pasteNotes(PatternData& data, int step, const StepCopy& copy, const Scale& sessionScale) {
    std::vector<Note> notes;
    for (Note note : copy.notes) {
        if (copy.pitched)
            note.pitch = remapNote(note.pitch, copy.scale, sessionScale);
        notes.push_back(moveNote(note, 0, step, data.bars));
    }
    std::vector<Note> present = notesOf(data, step);
    for (Note& note : present)
        note.pitch = soundingPitch(data, note, sessionScale);
    if (haveSameSound(notes, present))
        return;
    removeNotes(data, step);
    if (notes.empty())
        return;
    moveToScale(data, sessionScale);
    data.notes.insert(data.notes.end(), notes.begin(), notes.end());
    sortNotes(data.notes);
}

/// Removes the step values that mean something else for the knobs of the target. Gives the text for the
/// notice bar, or an empty text.
std::string removeOtherValues(StepSettings& settings, std::span<const Knob> from, std::span<const Knob> to) {
    int numRemoved = 0;
    for (std::size_t i = 0; i < settings.values.size(); ++i) {
        const bool fits = from.size() == to.size() && i < to.size() && from[i].hasSameMeaning(to[i]);
        if (settings.values[i] && !fits) {
            settings.values[i].reset();
            ++numRemoved;
        }
    }
    if (numRemoved == 0)
        return {};
    return settings.hasValue() ? kSomeKnobValues : kNoKnobValues;
}

/// The length that the interface shows.
struct ShownLength {
    ShownLength(const PatternData& data, int sessionBars)
        : pages(std::min(data.bars, sessionBars)), steps(std::min(data.steps, sessionBars * kStepsPerBar)) {}
    int pages;
    int steps;
};

} // namespace

PatternData patternOf(const TrackVersion& version) {
    const Part& part = version.part;
    return {part.pitched, part.notes,      part.scale,        part.bars,
            part.steps,   part.mutedSteps, part.stepSettings, version.modelNotes};
}

void setPattern(TrackVersion& version, PatternData data) {
    Part& part = version.part;
    part.pitched = data.pitched;
    part.notes = std::move(data.notes);
    part.scale = data.scale;
    part.bars = data.bars;
    part.steps = data.steps;
    part.mutedSteps = std::move(data.mutedSteps);
    part.stepSettings = std::move(data.stepSettings);
    version.modelNotes = std::move(data.modelNotes);
}

// --- notes ---

PatternResult addNote(PatternData& data, int step, int pitch, const Scale& sessionScale) {
    if (!hasStep(data, step))
        return {};
    if (data.notes.size() >= kMaxNotes)
        return {false, kTooManyNotes};
    PatternData copy = data;
    moveToScale(copy, sessionScale);
    copy.notes.push_back({step * kBeatsPerStep, kBeatsPerStep, limitPitch(pitch), kNewVelocity});
    sortNotes(copy.notes);
    if (hasTooManyEvents(data, copy))
        return {false, kTooManyHits};
    data = std::move(copy);
    return {true, {}};
}

PatternResult changeNote(PatternData& data, Note& note, const Note& wanted, const Scale& sessionScale) {
    const auto found = findNote(data, note, sessionScale);
    if (found == data.notes.end() || !std::isfinite(wanted.duration) || !std::isfinite(wanted.velocity))
        return {};
    const Note changed{note.start, std::clamp(wanted.duration, kMinNoteBeats, kMaxNoteBeats),
                       limitPitch(wanted.pitch), std::clamp(wanted.velocity, kMinVelocity, 1.0)};
    if (changed == note)
        return {};
    found->duration = changed.duration;
    found->velocity = changed.velocity;
    if (changed.pitch != note.pitch) {
        moveToScale(data, sessionScale); // `found` stays valid
        found->pitch = changed.pitch;
    }
    note = changed;
    return {true, {}};
}

PatternResult removeNote(PatternData& data, const Note& note, const Scale& sessionScale) {
    const auto found = findNote(data, note, sessionScale);
    if (found == data.notes.end())
        return {};
    data.notes.erase(found);
    return {true, {}};
}

PatternResult removeNotes(PatternData& data, int step) {
    if (!hasStep(data, step))
        return {};
    const auto isInStep = [&](const Note& note) { return stepOf(data.bars, note) == step; };
    return {std::erase_if(data.notes, isInStep) > 0, {}};
}

PatternResult removeNotes(PatternData& data, int step, int pitch, const Scale& sessionScale) {
    if (!hasStep(data, step))
        return {};
    const auto isWanted = [&](const Note& note) {
        return stepOf(data.bars, note) == step && soundingPitch(data, note, sessionScale) == pitch;
    };
    return {std::erase_if(data.notes, isWanted) > 0, {}};
}

PatternResult resetNotes(PatternData& data) {
    if (!data.modelNotes)
        return {};
    NoteSet old = std::move(*data.modelNotes);
    data.modelNotes.reset();
    data.notes = std::move(old.notes);
    data.scale = old.scale;
    data.bars = old.bars;
    data.steps = old.steps;
    return {true, {}};
}

int proposePitch(const PatternData& data, int step, const Scale& sessionScale, int sessionBars) {
    const ShownLength shown(data, sessionBars);
    // The steps after the end do not count for a step that plays.
    const int numSteps = step < shown.steps ? shown.steps : shown.pages * kStepsPerBar;
    if (step >= 0 && step < numSteps) {
        std::vector<std::optional<int>> lowest(static_cast<std::size_t>(numSteps));
        for (const Note& note : data.notes)
            if (const int s = stepOf(data.bars, note); s >= 0 && s < numSteps) {
                auto& entry = lowest[static_cast<std::size_t>(s)];
                const int pitch = soundingPitch(data, note, sessionScale);
                entry = std::min(entry.value_or(pitch), pitch);
            }
        for (int distance = 1; distance <= numSteps; ++distance)
            if (const auto pitch = lowest[static_cast<std::size_t>((step - distance + numSteps) % numSteps)])
                return *pitch;
    }
    return data.pitched ? kLowestNewRoot + sessionScale.root : kKick;
}

// --- steps ---

bool isStepEmpty(const PatternData& data, int step) {
    return findSettings(data.stepSettings, step) == nullptr &&
           std::none_of(data.notes.begin(), data.notes.end(),
                        [&](const Note& note) { return stepOf(data.bars, note) == step; });
}

bool isMuted(const PatternData& data, int step) {
    return std::binary_search(data.mutedSteps.begin(), data.mutedSteps.end(), step);
}

PatternResult setStepMuted(PatternData& data, int step, bool muted) {
    if (!hasStep(data, step) || isMuted(data, step) == muted)
        return {};
    const auto place = std::lower_bound(data.mutedSteps.begin(), data.mutedSteps.end(), step);
    if (muted)
        data.mutedSteps.insert(place, step);
    else
        data.mutedSteps.erase(place);
    return {true, {}};
}

PatternResult exchangeSteps(PatternData& data, int a, int b) {
    if (!hasStep(data, a) || !hasStep(data, b))
        return {};
    const auto other = [&](int step) { return step == a ? b : step == b ? a : step; };
    return apply(data, [&](PatternData& copy) {
        for (Note& note : copy.notes)
            if (const int step = stepOf(copy.bars, note); other(step) != step)
                note = moveNote(note, step, other(step), copy.bars);
        for (int& step : copy.mutedSteps)
            step = other(step);
        for (StepSettings& entry : copy.stepSettings)
            entry.step = other(entry.step);
        sortNotes(copy.notes);
        std::sort(copy.mutedSteps.begin(), copy.mutedSteps.end());
        std::sort(copy.stepSettings.begin(), copy.stepSettings.end(),
                  [](const StepSettings& x, const StepSettings& y) { return x.step < y.step; });
    });
}

PatternResult setShift(PatternData& data, int step, double shift) {
    if (!std::isfinite(shift))
        return {};
    return changeSettings(data, step,
                          [&](StepSettings& entry) { entry.shift = std::clamp(shift, -0.5, 0.5); });
}

PatternResult setRetrig(PatternData& data, int step, std::optional<Retrig> retrig) {
    if (retrig) {
        if (!std::isfinite(retrig->fade))
            return {};
        retrig->length = std::clamp(retrig->length, 1, kMaxSteps);
        retrig->fade = std::clamp(retrig->fade, -1.0, 1.0);
    }
    PatternData copy = data;
    PatternResult result = changeSettings(copy, step, [&](StepSettings& entry) { entry.retrig = retrig; });
    if (hasTooManyEvents(data, copy))
        return {false, kTooManyHits};
    data = std::move(copy);
    return result;
}

PatternResult setCondition(PatternData& data, int step, std::optional<StepCondition> condition) {
    if (condition) {
        // The numbers that the kind does not use keep their defaults, as in a file.
        StepCondition limited;
        limited.kind = condition->kind;
        limited.inverted = condition->inverted;
        if (condition->kind == StepCondition::Kind::probability)
            limited.percent = std::clamp(condition->percent, 1, kMaxPercent);
        if (condition->kind == StepCondition::Kind::ratio) {
            limited.b = std::clamp(condition->b, kMinRatioCycles, kMaxRatioCycles);
            limited.a = std::clamp(condition->a, 1, limited.b);
        }
        condition = limited;
    }
    return changeSettings(data, step, [&](StepSettings& entry) { entry.condition = condition; });
}

PatternResult setStepValue(PatternData& data, int step, int knob, std::optional<double> value) {
    if (knob < 0 || knob >= kKnobCount || (value && !std::isfinite(*value)))
        return {};
    return changeSettings(data, step, [&](StepSettings& entry) {
        entry.values[static_cast<std::size_t>(knob)] = value;
    });
}

PatternResult clearStepValues(PatternData& data, int step) {
    return changeSettings(data, step, [](StepSettings& entry) { entry.values = {}; });
}

// --- copy and paste of a step ---

std::optional<StepCopy> copyStep(const PatternData& data, int step, std::span<const Knob> knobs) {
    if (!hasStep(data, step))
        return std::nullopt;
    StepCopy copy;
    copy.pitched = data.pitched;
    copy.scale = data.scale;
    copy.notes = notesOf(data, step);
    for (Note& note : copy.notes)
        note.start -= step * kBeatsPerStep;
    copy.muted = isMuted(data, step);
    if (const StepSettings* settings = findSettings(data.stepSettings, step))
        copy.settings = *settings;
    copy.knobs.assign(knobs.begin(), knobs.end());
    return copy;
}

PasteResult pasteStep(PatternData& data, int step, const StepCopy& copy, std::span<const Knob> knobs,
                      const Scale& sessionScale) {
    const auto refuse = [](std::string problem) { return PasteResult{false, {false, std::move(problem)}}; };
    if (!hasStep(data, step))
        return refuse({});
    if (!copy.notes.empty() && copy.pitched != data.pitched)
        return refuse(kOtherKindOfNotes);
    PatternData next = data;
    pasteNotes(next, step, copy, sessionScale);
    setStepMuted(next, step, copy.muted);
    StepSettings settings = copy.settings;
    settings.step = step;
    std::string problem = removeOtherValues(settings, copy.knobs, knobs);
    changeSettings(next, step, [&](StepSettings& entry) { entry = settings; });
    if (next.notes.size() > kMaxNotes)
        return refuse(kTooManyNotes);
    if (hasTooManyEvents(data, next))
        return refuse(kTooManyHits);
    const bool changed = next != data;
    data = std::move(next);
    return {true, {changed, std::move(problem)}};
}

// --- length ---

PatternResult setSteps(PatternData& data, int steps, int sessionBars) {
    const ShownLength shown(data, sessionBars);
    steps = std::clamp(steps, 1, std::max(1, shown.pages * kStepsPerBar));
    if (steps == shown.steps)
        return {};
    changeBars(data, std::min(shown.pages, kBarChoices.back()));
    data.steps = std::min(steps, kMaxSteps);
    return {true, {}};
}

PatternResult setPages(PatternData& data, int pages, int sessionBars) {
    const ShownLength shown(data, sessionBars);
    const bool isUsable = pages >= 1 && pages <= std::min(sessionBars, kBarChoices.back());
    if (!isUsable || pages == shown.pages || shown.pages < 1)
        return {};
    const PatternData before = data;
    const bool playsAll = shown.steps == shown.pages * kStepsPerBar;
    changeBars(data, pages);
    data.steps = playsAll ? pages * kStepsPerBar : std::min(shown.steps, pages * kStepsPerBar);
    std::vector<int> emptyPages;
    for (int page = shown.pages; page < pages; ++page) {
        if (!isPageEmpty(before, page))
            continue;
        PatternData copy = data;
        copyPage(copy, before, page % shown.pages, page);
        if (copy.notes.size() > kMaxNotes || hasTooManyEvents(data, copy))
            emptyPages.push_back(page);
        else
            data = std::move(copy);
    }
    return {true, describeEmptyPages(emptyPages)};
}

int countEvents(const PatternData& data) {
    int count = 0;
    for (const Note& note : data.notes) {
        const StepSettings* settings = findSettings(data.stepSettings, stepOf(data.bars, note));
        count += settings != nullptr && settings->retrig ? countHits(*settings->retrig) : 1;
    }
    return count;
}

} // namespace octet
