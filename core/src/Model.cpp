#include "octet/core/Model.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace octet {
namespace {

std::string format(const char* pattern, double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, pattern, value);
    return buffer;
}

/// Unlike std::clamp, this gives `low` for NaN: a bad value from a host must not get to the audio engine.
double limit(double value, double low, double high) {
    return std::fmin(std::fmax(value, low), high);
}

} // namespace

bool Knob::isLogarithmic() const {
    return (unit == "Hz" || unit == "s") && min > 0.0 && max / min >= 8.0;
}

double Knob::toNormalised(double nativeValue) const {
    if (!(max > min))
        return 0.0;
    const double v = limit(nativeValue, min, max);
    return isLogarithmic() ? std::log(v / min) / std::log(max / min) : (v - min) / (max - min);
}

double Knob::fromNormalised(double position) const {
    const double x = limit(position, 0.0, 1.0);
    const double v = isLogarithmic() ? min * std::pow(max / min, x) : min + x * (max - min);
    return limit(v, min, max);
}

bool Knob::hasSameMeaning(const Knob& other) const {
    return label == other.label && unit == other.unit && min == other.min && max == other.max;
}

std::string Knob::displayValue() const {
    if (unit == "%" && max <= 1.5)
        return format("%.0f %%", value * 100.0);
    if (unit == "Hz") {
        if (value >= 1000.0)
            return format("%.1f kHz", value / 1000.0);
        return format(value < 20.0 ? "%.1f Hz" : "%.0f Hz", value);
    }
    if (unit == "s")
        return value < 1.0 ? format("%.0f ms", value * 1000.0) : format("%.2f s", value);
    const double range = max - min;
    const auto text = format(range >= 50.0 ? "%.0f" : range >= 5.0 ? "%.1f" : "%.2f", value);
    return unit.empty() ? text : text + " " + unit;
}

std::string_view name(KnobPage page) {
    constexpr std::array<std::string_view, kKnobCount / kKnobsPerPage> names{"Texture", "Shape", "Effects",
                                                                             "Filter"};
    return names[static_cast<std::size_t>(page)];
}

KnobPage pageOfKnob(int knob) noexcept {
    return static_cast<KnobPage>(knob / kKnobsPerPage);
}

std::string displayPlace(std::size_t knob, bool hasPages) {
    if (!hasPages)
        return "Knob " + std::to_string(knob + 1);
    return std::string(name(pageOfKnob(static_cast<int>(knob)))) + " " +
           std::to_string(knob % kKnobsPerPage + 1);
}

KnobList::KnobList(int size) : size_(size <= kOldKnobCount ? kOldKnobCount : kKnobCount) {}

KnobList::KnobList(std::initializer_list<Knob> knobs) : KnobList(static_cast<int>(knobs.size())) {
    std::copy_n(knobs.begin(), std::min(knobs.size(), size_), knobs_.begin());
}

bool KnobList::operator==(const KnobList& other) const {
    return std::equal(begin(), end(), other.begin(), other.end());
}

const std::string& codeSection(const TrackCode& code, std::string_view name) {
    static const std::string none;
    const auto found = std::find_if(code.begin(), code.end(), [&](const auto& s) { return s.name == name; });
    return found == code.end() ? none : found->text;
}

std::string_view name(RetrigRate rate) {
    switch (rate) {
    case RetrigRate::r8:
        return "1/8";
    case RetrigRate::r8t:
        return "1/8T";
    case RetrigRate::r16:
        return "1/16";
    case RetrigRate::r16t:
        return "1/16T";
    case RetrigRate::r32:
        return "1/32";
    case RetrigRate::r32t:
        return "1/32T";
    case RetrigRate::r64:
        return "1/64";
    case RetrigRate::r64t:
        return "1/64T";
    }
    return "1/32";
}

double intervalSteps(RetrigRate rate) {
    switch (rate) {
    case RetrigRate::r8:
        return 2.0;
    case RetrigRate::r8t:
        return 4.0 / 3.0;
    case RetrigRate::r16:
        return 1.0;
    case RetrigRate::r16t:
        return 2.0 / 3.0;
    case RetrigRate::r32:
        return 1.0 / 2.0;
    case RetrigRate::r32t:
        return 1.0 / 3.0;
    case RetrigRate::r64:
        return 1.0 / 4.0;
    case RetrigRate::r64t:
        return 1.0 / 6.0;
    }
    return 1.0 / 2.0;
}

int countHits(const Retrig& retrig) {
    // The small number removes the rounding error of the triplets.
    return std::max(1, static_cast<int>(std::ceil(retrig.length / intervalSteps(retrig.rate) - 1e-6)));
}

const StepSettings* findSettings(const std::vector<StepSettings>& list, int step) {
    const auto found = std::lower_bound(list.begin(), list.end(), step,
                                        [](const StepSettings& entry, int s) { return entry.step < s; });
    return found != list.end() && found->step == step ? &*found : nullptr;
}

bool StepSettings::hasValue() const {
    return std::any_of(values.begin(), values.end(), [](const auto& value) { return value.has_value(); });
}

int playedSteps(const Part& part, int sessionBars) {
    return std::max(0, std::min(part.steps, sessionBars * kStepsPerBar));
}

int stepOf(int bars, const Note& note) {
    if (!(note.start >= 0.0)) // also for NaN
        return -1;
    constexpr double kStepsPerBeat = static_cast<double>(kStepsPerBar) / kBeatsPerBar;
    constexpr double kLastStep = 1e9; // the conversion of a larger number is not defined
    // The small number puts a start such as 0.7499999 in the step that the author meant.
    const int step = static_cast<int>(std::min(note.start * kStepsPerBeat + 1e-6, kLastStep));
    const bool startsInside = note.start < bars * kBeatsPerBar;
    return startsInside ? std::min(step, bars * kStepsPerBar - 1) : step;
}

int stepOf(const Part& part, const Note& note) {
    return stepOf(part.bars, note);
}

int countNotes(const Part& part) {
    return static_cast<int>(std::count_if(part.notes.begin(), part.notes.end(), [&](const Note& note) {
        return stepOf(part, note) < part.steps;
    }));
}

void replaceKnob(Part& part, std::size_t index, const Knob& knob) {
    if (index >= part.knobs.size())
        return;
    Knob& old = part.knobs[index];
    const bool keepsValues = old.hasSameMeaning(knob);
    old = knob;
    if (keepsValues)
        return;
    for (StepSettings& settings : part.stepSettings)
        settings.values[index].reset();
    std::erase_if(part.stepSettings, [](const StepSettings& settings) { return settings.isEmpty(); });
}

std::string displayLength(int steps) {
    const bool isFullBars = steps % kStepsPerBar == 0;
    const int count = isFullBars ? steps / kStepsPerBar : steps;
    return std::to_string(count) + (isFullBars ? " bar" : " step") + (count == 1 ? "" : "s");
}

std::string_view name(VersionOrigin origin) {
    switch (origin) {
    case VersionOrigin::example:
        return "example";
    case VersionOrigin::imported:
        return "imported";
    case VersionOrigin::preset:
        return "preset";
    case VersionOrigin::generated:
        return "generated";
    case VersionOrigin::repaired:
        return "repaired";
    }
    return "example";
}

/// Without `default`, so that the compiler finds a new origin.
bool hasExaminedText(const TrackVersion& version) {
    switch (version.origin) {
    case VersionOrigin::imported:
    case VersionOrigin::preset: // the file can come from a different person
        return false;
    case VersionOrigin::example:
    case VersionOrigin::generated:
    case VersionOrigin::repaired:
        return true;
    }
    return false;
}

const TrackVersion* Track::current() const {
    const bool valid = currentVersion >= 0 && currentVersion < static_cast<int>(versions.size());
    return valid ? &versions[static_cast<std::size_t>(currentVersion)] : nullptr;
}

TrackVersion* Track::current() {
    return const_cast<TrackVersion*>(std::as_const(*this).current());
}

const Track* Session::find(std::uint64_t id) const {
    const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.id == id; });
    return found == tracks.end() ? nullptr : &*found;
}

Track* Session::find(std::uint64_t id) {
    return const_cast<Track*>(std::as_const(*this).find(id));
}

int Session::freeSlot() const {
    for (int slot = 0; slot < kMaxTracks; ++slot)
        if (std::none_of(tracks.begin(), tracks.end(), [&](const Track& t) { return t.slot == slot; }))
            return slot;
    return -1;
}

bool isAudible(const Session& session, const Track& track) {
    const bool anySolo = std::any_of(session.tracks.begin(), session.tracks.end(),
                                     [](const Track& other) { return other.solo; });
    return !track.mute && track.volume > 0.0 && (track.solo || !anySolo);
}

bool canAdapt(const Session& session, const Track& track) {
    const TrackVersion* version = track.current();
    return version != nullptr && version->backendId == session.backendId;
}

bool isAdaptOn(const Session& session, const Track& track) {
    return track.adapt.value_or(false) && canAdapt(session, track);
}

int newPartBars(const Session& session) {
    return std::min(session.bars, kBarChoices.back());
}

Session makeNewSession(std::string backendId) {
    Session session;
    session.backendId = std::move(backendId);
    Track track;
    track.id = session.nextTrackId++;
    session.tracks.push_back(std::move(track));
    return session;
}

} // namespace octet
