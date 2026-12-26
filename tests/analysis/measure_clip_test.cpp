// The measured values of a clip (F5). All signals come from code, so the correct values are known.
#include "octet/analysis/ClipAnalysis.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <thread>
#include <vector>

using namespace octet;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

using Samples = std::vector<float>;

std::size_t toSamples(double seconds) {
    return static_cast<std::size_t>(std::lround(seconds * kClipSampleRate));
}

Samples silence(double seconds) {
    return Samples(toSamples(seconds), 0.0f);
}

double frequencyOf(int note) {
    return 440.0 * std::exp2((note - 69) / 12.0);
}

ClipMeasurements measure(const Samples& samples) {
    return measureClip(samples, samples);
}

/// White noise with the same samples in each run.
Samples makeNoise(double seconds, unsigned seed = 1) {
    std::mt19937 random(seed);
    Samples samples = silence(seconds);
    for (float& sample : samples)
        sample = static_cast<float>(random()) / static_cast<float>(std::mt19937::max()) - 0.5f;
    return samples;
}

/// Adds a tone with the harmonics 1/n up to `numHarmonics` that are below 11 kHz, an attack of 3 ms and a
/// release of 10 ms.
void addTone(Samples& out, double start, double length, int note, int numHarmonics, double level = 0.3) {
    const std::size_t first = toSamples(start);
    const std::size_t count = std::min(toSamples(length), out.size() - std::min(out.size(), first));
    for (std::size_t i = 0; i < count; ++i) {
        const double time = static_cast<double>(i) / kClipSampleRate;
        const double envelope = std::min({1.0, time / 0.003, (length - time) / 0.01});
        double value = 0.0;
        for (int n = 1; n <= numHarmonics && n * frequencyOf(note) < kClipSampleRate / 4.0; ++n)
            value += std::sin(2.0 * std::numbers::pi * n * frequencyOf(note) * time) / n;
        out[first + i] += static_cast<float>(level * envelope * value);
    }
}

/// Adds a burst that ends after some milliseconds: a kick at 55 Hz, a snare or a hat.
enum class Drum { kick, snare, hat };
void addDrum(Samples& out, double start, Drum drum) {
    static const Samples noise = makeNoise(0.5);
    const std::size_t first = toSamples(start);
    float before = 0.0f;
    for (std::size_t i = 0; i < noise.size() && first + i < out.size(); ++i) {
        const double time = static_cast<double>(i) / kClipSampleRate;
        double value = 0.0;
        if (drum == Drum::kick)
            value = 0.9 * std::exp(-time / 0.08) * std::sin(2.0 * std::numbers::pi * 55.0 * time);
        else if (drum == Drum::hat) // the difference has mostly high frequencies
            value = 0.4 * std::exp(-time / 0.02) * (noise[i] - before);
        else
            value = 0.6 * std::exp(-time / 0.05) *
                    (noise[i] + 0.5 * std::sin(2.0 * std::numbers::pi * 400.0 * time));
        before = noise[i];
        out[first + i] += static_cast<float>(value);
    }
}

bool isAlmost(double value, double expected) {
    return std::abs(value / expected - 1.0) <= 0.002; // the spec permits 0.01
}

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();

/// A list with all numbers of the measurement.
std::vector<double> numbersOf(const ClipMeasurements& m) {
    std::vector<double> values{m.length,     m.loudness,         m.peak,
                               m.tempo,      m.attack,           m.decay,
                               m.brightness, m.lowestBrightness, m.highestBrightness,
                               m.noiseShare, m.stereoWidth};
    values.insert(values.end(), m.bands.begin(), m.bands.end());
    values.insert(values.end(), m.harmonics.begin(), m.harmonics.end());
    for (const ClipNote& note : m.notes)
        values.insert(values.end(), {note.start, note.length, note.velocity});
    return values;
}

void checkLimits(const ClipMeasurements& m) {
    for (const double value : numbersOf(m))
        CHECK(std::isfinite(value));
    for (const auto& row : m.accents)
        for (const int digit : row)
            CHECK((digit >= 0 && digit <= 9));
    for (const int digit : m.pitchClasses)
        CHECK((digit >= 0 && digit <= 9));
    for (const ClipNote& note : m.notes)
        CHECK((note.note >= 0 && note.note <= 127 && note.length > 0.0 && note.velocity <= 1.0));
    CHECK(m.notes.size() <= 64);
    CHECK((m.notes.empty() == (m.notesConfidence == Confidence::none)));
    CHECK((m.key.type == ScaleType::minor || m.key.type == ScaleType::major));
}

} // namespace

TEST_CASE("A click track gives its tempo, or the half or the double (F5)") {
    const double tempo = GENERATE(90.0, 124.0, 170.0);
    CAPTURE(tempo);
    Samples clip = silence(16.0);
    for (double time = 0.13; time < 16.0; time += 60.0 / tempo)
        for (std::size_t i = toSamples(time); i < std::min(clip.size(), toSamples(time + 0.002)); ++i)
            clip[i] = i % 2 == 0 ? 0.8f : -0.8f;
    const ClipMeasurements result = measure(clip);
    CHECK(result.tempoConfidence == Confidence::high);
    CAPTURE(result.tempo);
    CHECK((isAlmost(result.tempo, tempo) || isAlmost(result.tempo, tempo / 2.0) ||
           isAlmost(result.tempo, 2.0 * tempo)));
    CHECK(result.envelopeConfidence == Confidence::medium); // not a clip with one voice
    CHECK(result.attack < 3.0);
    CHECK(result.decay < 20.0);
    CHECK(result.notesConfidence == Confidence::none);
}

TEST_CASE("The confidence of the tempo needs onsets and beats (F5)") {
    const auto clicks = [](double seconds, int count) {
        Samples clip = silence(seconds);
        for (int i = 0; i < count; ++i)
            addDrum(clip, 0.1 + 0.5 * i, Drum::snare);
        return measure(clip).tempoConfidence;
    };
    CHECK(clicks(8.0, 16) == Confidence::high);
    CHECK(clicks(3.5, 7) == Confidence::medium); // 7 beats
    CHECK(clicks(1.9, 4) == Confidence::none);
    CHECK(clicks(8.0, 3) == Confidence::none);
}

TEST_CASE("Drums give the accents of a bar, and its first beat is the one with the most low flux (F5)") {
    // At 120 beats per minute, a sixteenth note has 0.125 s. The clip starts on beat 3.
    Samples clip = silence(16.0);
    for (int step = 0; step < 128; ++step) {
        const int stepOfBar = (step + 8) % 16;
        const double time = 0.02 + 0.125 * step;
        if (stepOfBar == 0 || stepOfBar == 6)
            addDrum(clip, time, Drum::kick);
        if (stepOfBar == 4 || stepOfBar == 12)
            addDrum(clip, time, Drum::snare);
        if (stepOfBar % 4 == 2)
            addDrum(clip, time, Drum::hat);
    }
    const ClipMeasurements result = measure(clip);
    REQUIRE(isAlmost(result.tempo, 120.0));
    CHECK(result.tempoConfidence == Confidence::high);
    const auto& [low, middle, high] = result.accents;
    CHECK(low[0] >= 7);
    CHECK(low[6] >= 7);
    CHECK((low[2] <= 1 && low[8] <= 1 && low[10] <= 1));
    CHECK((middle[4] >= 2 && middle[12] >= 2));
    CHECK((middle[8] == 0 && middle[10] == 0));
    for (const std::size_t hat : {2u, 6u, 10u, 14u})
        CHECK(high[hat] >= 1);
    for (const std::size_t rest : {0u, 1u, 3u, 5u, 7u, 8u, 9u, 11u, 13u, 15u})
        CHECK(high[rest] == 0);
    int highest = 0;
    for (const auto& row : result.accents)
        highest = std::max(highest, *std::max_element(row.begin(), row.end()));
    CHECK(highest == 9);
}

TEST_CASE("A bar with three beats never gives a wrong tempo with a high confidence (F5)") {
    const double tempo = GENERATE(100.0, 120.0, 150.0, 180.0);
    Samples clip = silence(16.0);
    int beat = 0;
    for (double time = 0.02; time < 15.8; time += 60.0 / tempo)
        addDrum(clip, time, beat++ % 3 == 0 ? Drum::kick : Drum::hat);
    const ClipMeasurements result = measure(clip);
    CAPTURE(tempo, result.tempo);
    CHECK((result.tempoConfidence != Confidence::high || isAlmost(result.tempo, tempo)));
}

TEST_CASE("A melody gives each note with its start (F5)") {
    const std::vector<int> melody{45, 57, 60, 59, 64, 64, 52, 76, 48, 55, 57, 45};
    Samples clip = silence(6.5);
    std::vector<ClipNote> expected;
    for (std::size_t i = 0; i < melody.size(); ++i) {
        const double start = 0.25 + 0.5 * static_cast<double>(i);
        const double length = i % 3 == 0 ? 0.48 : 0.3;
        const double level = i % 2 == 0 ? 0.3 : 0.1;
        addTone(clip, start, length, melody[i], 20, level);
        expected.push_back({start, length, melody[i], level});
    }
    const ClipMeasurements result = measure(clip);
    CHECK(result.notesConfidence == Confidence::high);
    REQUIRE(result.notes.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        CHECK(result.notes[i].note == expected[i].note);
        CHECK_THAT(result.notes[i].start, WithinAbs(expected[i].start, 0.02));
        CHECK_THAT(result.notes[i].length, WithinAbs(expected[i].length, 0.06));
    }
    CHECK(result.notes[0].velocity > 0.8);
    CHECK_THAT(result.notes[1].velocity, WithinAbs(std::sqrt(1.0 / 3.0), 0.1));
}

TEST_CASE("A clip gives 64 notes at most (F5)") {
    Samples clip = silence(16.0);
    for (int i = 0; i < 80; ++i)
        addTone(clip, 0.2 * i, 0.15, 50 + i % 7, 8);
    const ClipMeasurements result = measure(clip);
    CHECK(result.notes.size() == 64);
    CHECK_THAT(result.notes.back().start, WithinAbs(0.2 * 63, 0.02));
}

namespace {

/// The notes that the measurement finds in tones of 0.45 s, one each 0.5 s.
std::vector<int> findMelody(const std::vector<int>& melody, int numHarmonics) {
    Samples clip = silence(0.5 * static_cast<double>(melody.size()));
    for (std::size_t i = 0; i < melody.size(); ++i)
        addTone(clip, 0.5 * static_cast<double>(i), 0.45, melody[i], numHarmonics);
    std::vector<int> found;
    for (const ClipNote& note : measure(clip).notes)
        found.push_back(note.note);
    return found;
}

} // namespace

TEST_CASE("Very low and very high notes keep their octave (F5)") {
    const int numHarmonics = GENERATE(1, 3, 20);
    CAPTURE(numHarmonics);
    const std::vector<std::vector<int>> melodies{{26, 24, 25, 23, 28, 26, 31, 33},
                                                 {87, 89, 90, 94, 92, 90, 89, 85},
                                                 {93, 95, 96, 100, 98, 96, 95, 91},
                                                 {105, 107, 103, 105}};
    for (const std::vector<int>& melody : melodies)
        CHECK(findMelody(melody, numHarmonics) == melody);
}

TEST_CASE("A tone outside of the range gives no note, and not a wrong one (F5)") {
    CHECK(findMelody({22, 21, 22, 21}, 1).empty());     // below 30 Hz
    CHECK(findMelody({110, 112, 111, 110}, 1).empty()); // above 4 kHz
}

TEST_CASE("A change of the note without a gap has its correct time (F5)") {
    // One sine that moves by a semitone. Its change is so soft that it gives no onset.
    Samples clip = silence(4.0);
    double phase = 0.0;
    for (std::size_t i = 0; i < clip.size(); ++i) {
        const bool isHigh = i / toSamples(0.5) % 2 == 1;
        phase += 2.0 * std::numbers::pi * frequencyOf(isHigh ? 58 : 57) / kClipSampleRate;
        clip[i] = static_cast<float>(0.3 * std::sin(phase));
    }
    const ClipMeasurements result = measure(clip);
    REQUIRE(result.notes.size() == 8);
    for (std::size_t i = 0; i < 7; ++i) {
        CAPTURE(i);
        const ClipNote& note = result.notes[i];
        CHECK_THAT(note.start, WithinAbs(0.5 * static_cast<double>(i), 0.015));
        CHECK_THAT(note.start + note.length, WithinAbs(0.5 * static_cast<double>(i + 1), 0.015));
    }
}

TEST_CASE("Two or more voices with a common period give no notes (F5)") {
    // The intervals above the lowest note.
    const std::vector<int> chord = GENERATE(std::vector<int>{7}, std::vector<int>{5}, std::vector<int>{16},
                                            std::vector<int>{9}, std::vector<int>{5, 9},
                                            std::vector<int>{7, 16}, std::vector<int>{4, 7});
    const int numHarmonics = GENERATE(1, 6);
    CAPTURE(chord, numHarmonics);
    Samples clip = silence(4.0);
    for (int i = 0; i < 8; ++i) {
        const int root = 48 + 2 * (i % 4);
        addTone(clip, 0.5 * i, 0.45, root, numHarmonics, 0.15);
        for (const int interval : chord)
            addTone(clip, 0.5 * i, 0.45, root + interval, numHarmonics, 0.15);
    }
    CHECK(measure(clip).notesConfidence == Confidence::none);
}

TEST_CASE("A bass without its first harmonic keeps its notes (F5)") {
    Samples clip = silence(4.0);
    for (int i = 0; i < 8; ++i) {
        addTone(clip, 0.5 * i, 0.45, 33 + 2 * (i % 4), 12, 0.3);
        addTone(clip, 0.5 * i, 0.45, 33 + 2 * (i % 4), 1, -0.3);
    }
    const ClipMeasurements result = measure(clip);
    REQUIRE(result.notes.size() == 8);
    CHECK(result.notes[0].note == 33);
    CHECK(result.notes[3].note == 39);
}

TEST_CASE("Chords give the key, but no notes (F5)") {
    struct Song {
        std::vector<std::vector<int>> chords;
        Scale key;
        Confidence confidence;
    };
    const Song song =
        GENERATE(Song{{{57, 60, 64}, {50, 57, 62, 65}, {52, 56, 59, 64}, {45, 57, 60, 64}},
                      {9, ScaleType::minor},
                      Confidence::medium},
                 Song{{{53, 57, 60}, {58, 62, 65}, {48, 55, 60, 64}, {53, 57, 60, 65}},
                      {5, ScaleType::major},
                      Confidence::high},
                 // C major fits almost as well. It is the relative key, so the confidence stays high.
                 Song{{{57, 60, 64}, {60, 64, 67}, {57, 60, 64}, {60, 64, 67}},
                      {9, ScaleType::minor},
                      Confidence::high});
    Samples clip = silence(8.0);
    for (std::size_t i = 0; i < song.chords.size(); ++i)
        for (const int note : song.chords[i])
            addTone(clip, 2.0 * static_cast<double>(i), 1.9, note, 6, 0.1);
    const ClipMeasurements result = measure(clip);
    CAPTURE(displayName(result.key), displayName(song.key));
    CHECK(result.key == song.key);
    CHECK(result.keyConfidence == song.confidence);
    CHECK(result.notesConfidence == Confidence::none);
    CHECK(*std::max_element(result.pitchClasses.begin(), result.pitchClasses.end()) == 9);
    CHECK(result.pitchClasses[static_cast<std::size_t>(song.key.root)] >= 5);
    CHECK(result.pitchClasses[static_cast<std::size_t>((song.key.root + 1) % 12)] <= 1);
}

TEST_CASE("Noise has no key and no notes (F5)") {
    const ClipMeasurements result = measure(makeNoise(5.0));
    CHECK(result.noiseShare > 75.0);
    CHECK(result.keyConfidence == Confidence::none);
    CHECK(result.notesConfidence == Confidence::none);
    CHECK((result.tempoConfidence == Confidence::none || result.tempoConfidence == Confidence::low));
    CHECK_THAT(result.brightness, WithinRel(11025.0, 0.1));
    CHECK(result.bands[5] == 0.0);
}

TEST_CASE("The key and the noise share do not need white noise: a dark noise is also noise (F5)") {
    Samples clip = makeNoise(5.0);
    double state = 0.0;
    for (float& sample : clip) {
        state += 0.05 * (sample - state); // a low-pass filter at about 350 Hz
        sample = static_cast<float>(state);
    }
    const ClipMeasurements result = measure(clip);
    CHECK(result.noiseShare > 75.0);
    CHECK(result.brightness < 6000.0);
}

TEST_CASE("A sine has one harmonic, its frequency as brightness, and no width (F5)") {
    Samples clip = silence(3.0);
    addTone(clip, 0.0, 3.0, 69, 1, 0.5);
    const ClipMeasurements result = measure(clip);
    CHECK_THAT(result.length, WithinAbs(3.0, 1e-9));
    CHECK_THAT(result.peak, WithinAbs(-6.0, 0.1));
    CHECK_THAT(result.loudness, WithinAbs(-9.0, 0.1));
    CHECK_THAT(result.brightness, WithinRel(440.0, 0.03));
    CHECK(result.noiseShare < 10.0);
    CHECK(result.stereoWidth == 0.0);
    CHECK(result.harmonics[0] == 0.0);
    for (std::size_t i = 1; i < result.harmonics.size(); ++i)
        CHECK(result.harmonics[i] < -60.0);
    CHECK(result.bands == std::array{result.bands[0], result.bands[1], 0.0, result.bands[3], result.bands[4],
                                     result.bands[5]});
    CHECK((result.bands[1] < -30.0 && result.bands[3] < -30.0));
    REQUIRE(result.notes.size() == 1);
    CHECK(result.notes[0].note == 69);
}

TEST_CASE("The harmonics are the levels of the loudest note (F5)") {
    Samples clip = silence(2.0);
    addTone(clip, 0.0, 0.8, 45, 1, 0.1);
    addTone(clip, 1.0, 0.8, 57, 8, 0.4);
    const ClipMeasurements result = measure(clip);
    for (std::size_t i = 0; i < result.harmonics.size(); ++i)
        CHECK_THAT(result.harmonics[i], WithinAbs(-20.0 * std::log10(static_cast<double>(i + 1)), 1.5));
}

TEST_CASE("The attack and the decay are the median of all sounds (F5)") {
    Samples clip = silence(8.0);
    constexpr double kAttack = 0.1;
    constexpr double kFall = 0.1; // the decay to -20 dB is ln(10) times longer
    for (int sound = 0; sound < 8; ++sound)
        for (std::size_t i = 0; i < toSamples(0.9); ++i) {
            const double time = static_cast<double>(i) / kClipSampleRate;
            const double level = time < kAttack ? time / kAttack : std::exp((kAttack - time) / kFall);
            double wave = 0.0;
            for (int n = 1; n <= 9; n += 2)
                wave += std::sin(2.0 * std::numbers::pi * 220.0 * n * time) / n;
            clip[toSamples(sound) + i] = static_cast<float>(0.5 * level * wave);
        }
    const ClipMeasurements result = measure(clip);
    CHECK(result.envelopeConfidence == Confidence::high);
    CHECK_THAT(result.attack, WithinAbs(80.0, 10.0)); // from 10 to 90 percent
    CHECK_THAT(result.decay, WithinAbs(230.0, 25.0));
}

namespace {

/// Adds the harmonics 1/n of all notes (MIDI numbers with cents) with a linear attack and release in seconds.
void addChord(Samples& out, double start, double length, const std::vector<double>& notes, int numHarmonics,
              double attack, double release) {
    for (std::size_t i = 0; i < toSamples(length); ++i) {
        const double time = static_cast<double>(i) / kClipSampleRate;
        const double level = std::min({1.0, time / attack, (length - time) / release});
        double value = 0.0;
        for (const double note : notes) {
            const double phase = 2.0 * std::numbers::pi * 440.0 * std::exp2((note - 69.0) / 12.0) * time;
            for (int n = 1; n <= numHarmonics; ++n)
                value += std::sin(n * phase) / n;
        }
        out[toSamples(start) + i] += static_cast<float>(0.05 * level * value);
    }
}

} // namespace

TEST_CASE("The beating of a chord does not change its attack and its decay (F5)") {
    struct Sound {
        std::vector<double> notes; // with cents
        double attack;             // milliseconds, from 0 to 100 percent
        int numHarmonics;
    };
    const std::vector<double> fifth{57.0, 64.0};
    const std::vector<double> triad{57.0, 61.0, 64.0};
    const std::vector<double> detuned{57.0, 57.12, 61.0, 61.12, 64.0, 64.12};
    const Sound sound =
        GENERATE_COPY(Sound{fifth, 3.0, 1}, Sound{fifth, 3.0, 4}, Sound{triad, 3.0, 1}, Sound{triad, 3.0, 4},
                      Sound{detuned, 3.0, 1}, Sound{detuned, 3.0, 4}, Sound{triad, 100.0, 4},
                      Sound{detuned, 100.0, 4}, Sound{detuned, 100.0, 8});
    CAPTURE(sound.notes, sound.attack, sound.numHarmonics);
    Samples clip = silence(8.0);
    for (int i = 0; i < 8; ++i)
        addChord(clip, i, 0.95, sound.notes, sound.numHarmonics, 0.001 * sound.attack, 0.01);
    const ClipMeasurements result = measure(clip);
    CHECK(result.envelopeConfidence == Confidence::medium);
    CHECK_THAT(result.attack, WithinAbs(0.8 * sound.attack, 30.0));
    CHECK_THAT(result.decay, WithinAbs(950.0 - sound.attack, 60.0));
}

TEST_CASE("A slow pad never has a short attack (F5)") {
    Samples clip = silence(16.0);
    for (int i = 0; i < 4; ++i)
        addChord(clip, 4.0 * i, 3.8, {57.0, 57.12, 61.0, 61.12, 64.0, 64.12}, 8, 0.6, 0.2);
    const ClipMeasurements result = measure(clip);
    CAPTURE(result.attack);
    CHECK((result.envelopeConfidence == Confidence::none || result.attack > 300.0));
}

TEST_CASE("The stereo width compares the middle and the side signal (F5)") {
    const Samples left = makeNoise(1.0, 1);
    const Samples right = makeNoise(1.0, 2);
    CHECK_THAT(measureClip(left, right).stereoWidth, WithinAbs(50.0, 2.0));
    Samples opposite = left;
    for (float& sample : opposite)
        sample = -sample;
    const ClipMeasurements result = measureClip(left, opposite); // the mono mix is silence
    CHECK(result.stereoWidth == 100.0);
    CHECK(result.peak == kLowestDecibels);
    checkLimits(result);
}

TEST_CASE("Each input gives finite values (F5)") {
    Samples clip;
    bool isSilent = true;
    SECTION("no samples") {}
    SECTION("one sample") {
        clip = {1.0f};
    }
    SECTION("silence") {
        clip = silence(5.0);
    }
    SECTION("0.2 seconds of silence") {
        clip = silence(kMinClipSeconds);
    }
    SECTION("a constant value") {
        clip = Samples(toSamples(5.0), GENERATE(0.7f, -1.0f, 0.1f));
    }
    SECTION("only samples that are not numbers") {
        clip = Samples(toSamples(1.0), GENERATE(kNaN, kInfinity, -kInfinity));
    }
    SECTION("0.2 seconds of a tone") {
        clip = silence(kMinClipSeconds);
        addTone(clip, 0.0, kMinClipSeconds, 60, 5);
        isSilent = false;
    }
    SECTION("some samples are not numbers, or very large") {
        clip = silence(3.0);
        addTone(clip, 0.0, 3.0, 60, 5);
        clip[1000] = kNaN;
        clip[2000] = kInfinity;
        clip[3000] = -kInfinity;
        clip[4000] = std::numeric_limits<float>::max();
        clip[5000] = std::numeric_limits<float>::lowest();
        isSilent = false;
    }
    SECTION("very small samples") {
        clip = Samples(toSamples(1.0), std::numeric_limits<float>::denorm_min());
    }
    SECTION("one click") {
        clip = silence(5.0);
        clip[toSamples(2.0)] = 1.0f;
        isSilent = false;
    }
    SECTION("the highest frequency") {
        clip = silence(3.0);
        for (std::size_t i = 0; i < clip.size(); ++i)
            clip[i] = i % 2 == 0 ? 1.0f : -1.0f;
        isSilent = false;
    }
    const ClipMeasurements result = measure(clip);
    checkLimits(result);
    CHECK((result.peak == kLowestDecibels) == isSilent);
    if (isSilent) {
        CHECK(result.tempoConfidence == Confidence::none);
        CHECK(result.keyConfidence == Confidence::none);
        CHECK(result.notesConfidence == Confidence::none);
        CHECK(result.envelopeConfidence == Confidence::none);
    }
    CHECK(result == measure(clip));
}

namespace {

/// 30 seconds with drums and a bass.
Samples makeSong() {
    Samples clip = silence(kMaxClipSeconds);
    for (int step = 0; step < 240; ++step) {
        const double time = 0.125 * step;
        if (step % 4 == 0)
            addDrum(clip, time, Drum::kick);
        if (step % 2 == 0)
            addDrum(clip, time, Drum::hat);
        addTone(clip, time, 0.11, 33 + step % 12, 10, 0.2);
    }
    return clip;
}

} // namespace

TEST_CASE("The level of the clip changes only the loudness (F5)") {
    Samples clip = makeSong();
    const ClipMeasurements loud = measure(clip);
    for (float& sample : clip)
        sample *= 0.0625f; // exact in a float
    ClipMeasurements quiet = measure(clip);
    CHECK_THAT(quiet.loudness, WithinAbs(loud.loudness - 24.08, 0.01));
    CHECK(quiet.tempo == loud.tempo);
    CHECK(quiet.accents == loud.accents);
    CHECK(quiet.key == loud.key);
    CHECK(quiet.notes.size() == loud.notes.size());
}

TEST_CASE("The same clip gives the same values on each thread (F5)") {
    const Samples clip = makeSong();
    const ClipMeasurements first = measure(clip);
    ClipMeasurements second;
    std::thread([&] { second = measure(clip); }).join();
    CHECK(first == second);
}

TEST_CASE("The measurement is fast and stops early after a cancel (F5)") {
    using Clock = std::chrono::steady_clock;
    const Samples clip = makeSong();
    const auto start = Clock::now();
    measure(clip);
    const auto complete = Clock::now() - start;
#ifdef NDEBUG
    CHECK(complete < std::chrono::seconds(5)); // about 0.2 s on an idle computer
#endif
    std::atomic<bool> cancelled{true};
    const auto cancelStart = Clock::now();
    const ClipMeasurements result = measureClip(clip, clip, &cancelled);
    CHECK(Clock::now() - cancelStart < complete / 2);
    CHECK(result.notes.empty());

    cancelled = false;
    std::thread other([&] { cancelled = true; });
    checkLimits(measureClip(clip, clip, &cancelled)); // a cancel at any time
    other.join();
}
