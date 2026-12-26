// Helpers for the tests of the Csound backend. They use only the public headers.
#pragma once
#include "octet/csound/CsoundBackend.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <utility>
#include <vector>

namespace octet::test {

inline Backend& backend() {
    static const std::unique_ptr<Backend> instance = makeCsoundBackend();
    return *instance;
}

inline Knob testKnob(double min, double max, double value) {
    return {"Knob", min, max, value, value, ""};
}

inline Part makeTestPart(std::string voice, std::string fx = "") {
    Part part;
    part.title = "Test";
    part.code = {{"voice", std::move(voice)}, {"fx", std::move(fx)}};
    part.knobs = {testKnob(0, 1, 0.5), testKnob(0, 1, 0.5), testKnob(0, 1, 0.5), testKnob(0, 1, 0.5)};
    part.notes = {{0.0, 0.5, 60, 0.8}, {1.0, 0.5, 67, 0.6}, {2.0, 0.5, 63, 1.0}, {4.0, 0.5, 58, 0.8}};
    part.bars = 2;
    part.steps = part.bars * kStepsPerBar;
    return part;
}

/// All four knobs are clearly audible in this part.
inline Part healthyPart() {
    return makeTestPart("kenv linsegr 0, 0.01, 1, 0.1, 0\n"
                        "asig vco2 0.3 * iVel * (0.2 + kK1), iFreq * (1 + kK2)\n"
                        "asig butterlp asig, 200 + 6000 * kK3\n"
                        "aL = asig * kenv\n"
                        "aR = asig * kenv",
                        "aL = aL * (0.1 + kK4)\n"
                        "aR = aR * (0.1 + kK4)");
}

/// 32 long notes in the first two bars that need more processor time than the check permits.
inline Part slowPart() {
    std::string voice = "i1 ftgenonce 0, 0, 1024, 20, 2, 1\nasum = 0\n";
    for (int i = 0; i < 40; ++i)
        voice += "a1 grain3 iFreq, 0, 0, 0, 0.05, 400, 40, -1, i1, 0, 0\nasum += a1\n";
    Part part = makeTestPart(voice + "aL = asum * 0.05\naR = aL",
                             "kall = (0.5 + kK1) * (0.5 + kK2) * (0.5 + kK3) * (0.5 + kK4)\n"
                             "aL = aL * kall\naR = aR * kall");
    part.notes.clear();
    for (int i = 0; i < 32; ++i)
        part.notes.push_back({i * 0.25, 8.0 - i * 0.25, 40 + i, 0.8});
    return part;
}

/// A low average load, but each voice does the work of half a second in four control periods.
inline Part peakPart() {
    std::string voice = "aL oscili 0.2 * (0.2 + kK1), iFreq\nkc init 0\nkc = kc + 1\nif kc % 750 < 4 then\n";
    for (int i = 0; i < 250; ++i)
        voice += "a1 tonex aL, 500, 32\n";
    Part part =
        makeTestPart(voice + "endif\naL = aL + a1 * 0.00001\naR = aL",
                     "kall = (0.5 + kK2) * (0.5 + kK3) * (0.5 + kK4)\naL = aL * kall\naR = aR * kall");
    part.notes.clear();
    for (int i = 0; i < 8 * 24; ++i)
        part.notes.push_back({static_cast<double>(i / 24), 1.0, 40 + i % 24, 0.8});
    return part;
}

/// An error of an opcode during playback: too many grains overlap when knob 1 is high.
inline const std::string kGrainError = "iw ftgenonce 0, 0, 1024, 20, 2, 1\n"
                                       "is ftgenonce 0, 0, 1024, 10, 1\n"
                                       "a1 grain3 440, 0, 0, 0, 0.05, 1000 + 1500 * kK1, 99, is, iw, 0, 0\n"
                                       "aL = aL + a1 * 0.02\naR = aL";

inline const Part& example(const std::string& title) {
    static const std::vector<TrackVersion> examples = backend().examples();
    const auto titleOf = [](const TrackVersion& version) { return version.part.title; };
    return std::ranges::find(examples, title, titleOf)->part;
}

/// The knobs of a part that are not audible in the check: "s" is silent, "h" is hidden by a lock.
inline std::string knobEffects(const Part& part, const CheckResult& result) {
    std::string text;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        if (const KnobEffect effect = result.knobEffects[i]; effect != KnobEffect::audible)
            text += (effect == KnobEffect::silent ? " s" : " h") + std::to_string(i + 1);
    return text;
}

inline std::array<double, kKnobCount> startValues(const Part& part) {
    std::array<double, kKnobCount> values{};
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        values[i] = part.knobs[i].value;
    return values;
}

struct Stereo {
    std::vector<float> left;
    std::vector<float> right;
    bool operator==(const Stereo&) const = default;
};

inline std::unique_ptr<Instrument> load(const Part& part, double sampleRate = 48000.0) {
    return backend().load(part, 120.0, {.sampleRate = sampleRate, .maxBlockSize = 4096}).instrument;
}

/// Turns the notes of a part into events with sample positions.
inline std::vector<NoteEvent> eventsOf(const Part& part, double tempo = 120.0, double sampleRate = 48000.0) {
    std::vector<NoteEvent> events;
    for (const Note& note : part.notes)
        events.push_back({static_cast<int>(std::lround(note.start * 60.0 / tempo * sampleRate)), note.pitch,
                          static_cast<float>(note.velocity), note.duration * 60.0 / tempo});
    return events;
}

/// The events of the block that starts at `position`, with positions from the start of the block.
template <typename Event>
std::vector<Event> eventsInBlock(const std::vector<Event>& events, int position, int numSamples) {
    std::vector<Event> result;
    for (Event event : events)
        if (event.sampleOffset >= position && event.sampleOffset < position + numSamples) {
            event.sampleOffset -= position;
            result.push_back(event);
        }
    return result;
}

/// Renders events that have positions from the start of the audio. The block sizes repeat. The audio starts
/// without step values.
inline Stereo render(Instrument& instrument, const std::vector<NoteEvent>& events, int numSamples,
                     const std::vector<int>& blockSizes, const std::array<double, kKnobCount>& knobs,
                     const std::vector<StepValueEvent>& stepValues = {}) {
    Stereo audio{std::vector<float>(static_cast<std::size_t>(numSamples), 9.0F),
                 std::vector<float>(static_cast<std::size_t>(numSamples), 9.0F)};
    std::size_t blockIndex = 0;
    StepValues lastValues;
    for (int position = 0; position < numSamples;) {
        RenderBlock block;
        block.numSamples = std::min(blockSizes[blockIndex++ % blockSizes.size()], numSamples - position);
        const auto notes = eventsInBlock(events, position, block.numSamples);
        const auto values = eventsInBlock(stepValues, position, block.numSamples);
        block.notes = notes;
        block.knobs = knobs;
        block.stepValues = lastValues;
        block.stepValueEvents = values;
        block.left = audio.left.data() + position;
        block.right = audio.right.data() + position;
        instrument.render(block);
        if (!values.empty())
            lastValues = values.back().values;
        position += block.numSamples;
    }
    return audio;
}

/// The largest jump between two samples, and the largest sample.
struct Extremes {
    double jump = 0.0;
    double peak = 0.0;
};

inline Extremes extremesOf(const Stereo& audio) {
    Extremes result;
    for (const std::vector<float>* channel : {&audio.left, &audio.right}) {
        double last = 0.0;
        for (const double sample : *channel) {
            result.jump = std::max(result.jump, std::abs(sample - last));
            result.peak = std::max(result.peak, std::abs(sample));
            last = sample;
        }
    }
    return result;
}

/// How loud the click of a fast knob is (F6). Step values move the knob between its minimum and its maximum
/// at each sixteenth for two seconds. The result compares the largest jump and the peak with the renders in
/// which the knob stays at one end, and gives the larger factor. A number near 1 means that there is no
/// click. The result is infinite if the part does not load.
inline double clickFactor(const Part& part, std::size_t knob) {
    constexpr int kLength = 2 * 48000;
    constexpr int kSixteenth = 6000;
    const std::vector<NoteEvent> events = eventsOf(part);
    const std::array ends = {part.knobs[knob].min, part.knobs[knob].max};
    if (load(part) == nullptr)
        return INFINITY;
    const auto play = [&](double value, const std::vector<StepValueEvent>& stepValues) {
        auto knobs = startValues(part);
        knobs[knob] = value;
        return extremesOf(render(*load(part), events, kLength, {512}, knobs, stepValues));
    };
    Extremes fixed;
    for (const double end : ends) {
        const Extremes extremes = play(end, {});
        fixed = {std::max(fixed.jump, extremes.jump), std::max(fixed.peak, extremes.peak)};
    }
    double factor = 0.0;
    for (const std::size_t first : {0U, 1U}) {
        std::vector<StepValueEvent> changes;
        for (int step = 0; step * kSixteenth < kLength; ++step) {
            StepValueEvent change{step * kSixteenth, {}};
            change.values.value[knob] = ends[(first + static_cast<std::size_t>(step)) % 2];
            change.values.mask = static_cast<std::uint16_t>(1U << knob);
            changes.push_back(change);
        }
        const Extremes moved = play(ends[first], changes);
        factor = std::max({factor, moved.jump / fixed.jump, moved.peak / fixed.peak});
    }
    return factor;
}

/// The butter filters whose cutoff or bandwidth is not fixed. They click when it changes fast (F6).
inline int movingFilters(const std::string& code) {
    static const std::regex filter(
        R"(\bbutter(?:lp|hp|bp|br)(?: [^,\n]*,[^\n]*|(?::a)?\([^,\n]*,[^\n)]*)\b[ak][\w(])");
    return static_cast<int>(
        std::distance(std::sregex_iterator(code.begin(), code.end(), filter), std::sregex_iterator()));
}

inline int firstSound(const std::vector<float>& channel) {
    const auto found = std::ranges::find_if(channel, [](float sample) { return sample != 0.0F; });
    return found == channel.end() ? -1 : static_cast<int>(found - channel.begin());
}

inline int lastSound(const std::vector<float>& channel) {
    for (std::size_t i = channel.size(); i > 0; --i)
        if (channel[i - 1] != 0.0F)
            return static_cast<int>(i) - 1;
    return -1;
}

inline double rms(const std::vector<float>& channel, int start, int count) {
    double sum = 0.0;
    for (int i = start; i < start + count; ++i) {
        const double sample = channel[static_cast<std::size_t>(i)];
        sum += sample * sample;
    }
    return std::sqrt(sum / count);
}

/// Plays a part, resets the instrument, and plays the part again. True if the second pass is equal to the
/// first pass of a new instrument. The position of the reset is usually not at the end of a Csound frame.
inline bool resetEqualsLoad(const Part& part, int samplesBeforeReset) {
    constexpr int kLength = 2 * 48000;
    const std::vector<NoteEvent> events = eventsOf(part);
    const auto knobs = startValues(part);
    auto otherKnobs = knobs;
    for (std::size_t i = 0; i < part.knobs.size(); ++i)
        otherKnobs[i] = part.knobs[i].max;
    const auto fresh = load(part);
    const auto used = load(part);
    if (fresh == nullptr || used == nullptr)
        return false;
    const Stereo reference = render(*fresh, events, kLength, {512}, knobs);
    render(*used, events, samplesBeforeReset, {512}, otherKnobs);
    used->reset();
    if (firstSound(reference.left) < 0 || render(*used, events, kLength, {480}, knobs) != reference)
        return false;
    used->reset();
    used->reset();
    return render(*used, events, kLength, {33}, knobs) == reference;
}

} // namespace octet::test
