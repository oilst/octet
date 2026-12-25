// The built-in examples (B3) and the reference text for the model (B2, C6, C7).
#include "../../backends/csound/src/ReferenceText.h"
#include "../../core/src/composition.h"
#include "CsoundTestSupport.h"
#include "octet/core/Preset.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <regex>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::ContainsSubstring;

namespace {

struct TextExample {
    Part part;
    std::string knobLine;
};

/// Reads the examples from the text in the same way as a model: knobs, voice code, effect code. The text has
/// no notes, so these come from the recipes.
std::vector<TextExample> examplesIn(const std::string& text) {
    static const std::regex example(R"(\nKnobs: ([^\n]*)\nvoice:\n([\s\S]*?)\nfx:\n([\s\S]*?)\n(?=\n|$))");
    static const std::regex knob(R"(kK\d ([^,]*?) (-?[\d.]+) to (-?[\d.]+)[^,]*?, starts at (-?[\d.]+))");
    const std::vector<csound::Recipe> recipes = csound::referenceRecipes();
    std::vector<TextExample> found;
    for (std::sregex_iterator it(text.begin(), text.end(), example); it != std::sregex_iterator(); ++it) {
        TextExample result{makeTestPart((*it)[2], (*it)[3]), (*it)[1]};
        const Part& recipe = recipes.at(found.size()).part;
        result.part.notes = recipe.notes;
        result.part.pitched = recipe.pitched;
        std::size_t index = 0;
        for (std::sregex_iterator k(result.knobLine.begin(), result.knobLine.end(), knob);
             k != std::sregex_iterator() && index < kKnobCount; ++k)
            result.part.knobs[index++] = {
                (*k)[1], std::stod((*k)[2]), std::stod((*k)[3]), std::stod((*k)[4]), std::stod((*k)[4]), ""};
        REQUIRE(index == kKnobCount);
        found.push_back(result);
    }
    return found;
}

} // namespace

TEST_CASE("The examples are complete", "[csound][examples]") {
    const std::vector<TrackVersion> examples = backend().examples();
    REQUIRE(examples.size() == 6);
    CHECK(examples[0].part.title == "House kit");
    CHECK(examples[1].part.title == "Disco bass");
    CHECK(examples[2].part.title == "Dub chords");
    CHECK(examples[3].part.title == "Glass bells");
    for (const TrackVersion& version : examples) {
        INFO(version.part.title);
        CHECK(version.number == 1);
        CHECK(version.backendId == "csound");
        CHECK(version.origin == VersionOrigin::example);
        CHECK_FALSE(version.prompt.empty());
        CHECK(version.part.title.size() <= 14);
        CHECK(version.part.bars == 4);
        CHECK(version.part.scale == Scale{0, ScaleType::minor});
        CHECK(std::ranges::is_sorted(version.part.notes, {}, &Note::start));
        for (const Note& note : version.part.notes) {
            CHECK(note.start >= 0.0);
            CHECK(note.start < 16.0);
            // The bass and the bells of the prototype contain some notes outside C minor.
            constexpr std::array kMinorScale = {0, 2, 3, 5, 7, 8, 10};
            if (version.part.title == "Dub chords" || version.part.title == "Grain cloud" ||
                version.part.title == "Wood harp")
                CHECK(std::ranges::find(kMinorScale, note.pitch % 12) != kMinorScale.end());
        }
        for (const Knob& knob : version.part.knobs) {
            CHECK(knob.min < knob.max);
            CHECK(knob.value == knob.def);
            CHECK(knob.label.size() <= 10);
        }
    }
}

TEST_CASE("All examples pass the check with four audible knobs and the stored gain", "[csound][examples]") {
    for (const TrackVersion& version : backend().examples()) {
        const CheckResult result = backend().check({.part = version.part});
        INFO(version.part.title << ": " << result.error);
        CHECK(result.ok);
        CHECK(result.knobAudible == std::array{true, true, true, true});
        CHECK(version.part.gain == Catch::Approx(result.gain).epsilon(0.03));
        CHECK(result.cpuLoad < 0.2);
    }
}

TEST_CASE("The sounds of the examples pass the check with the test pattern (F4)", "[csound][examples]") {
    for (TrackVersion& version : backend().examples()) {
        setPattern(version, makeTestPattern(version.part.pitched, version.part.scale));
        const CheckResult result = backend().check({.part = version.part});
        INFO(version.part.title << ": " << result.error);
        CHECK(result.ok);
        CHECK(result.knobAudible == std::array{true, true, true, true});
    }
}

TEST_CASE("A preset with the patch of an example passes the check on an empty track (F3)",
          "[csound][examples]") {
    const Scale scale{11, ScaleType::dorian}; // the highest root of the test pattern
    for (const TrackVersion& example : backend().examples()) {
        const auto parsed = parsePreset(writePreset(makePreset(example, PresetContent::patch)));
        REQUIRE(parsed.preset);
        const Part part = joinPreset(*parsed.preset, nullptr, scale).version.part;
        const CheckResult result = backend().check({.part = part});
        INFO(example.part.title << ": " << result.error);
        CHECK(result.ok);
        CHECK(result.gain > 0.0);
        CHECK(result.knobAudible == std::array{true, true, true, true});
    }
}

TEST_CASE("The slowest blocks of all examples and recipes have a good margin", "[csound][examples]") {
    std::vector<Part> parts;
    for (const TrackVersion& version : backend().examples())
        parts.push_back(version.part);
    for (const TextExample& example : examplesIn(backend().referenceText()))
        parts.push_back(example.part);
    for (const double sampleRate : {44100.0, 96000.0})
        for (const Part& part : parts) {
            const LoadResult result =
                backend().load(part, 120.0, {.sampleRate = sampleRate, .measureLoad = true});
            INFO(part.title << " at " << sampleRate << " Hz");
            CHECK(result.peakLoad < 0.5);
        }
}

TEST_CASE("All examples and recipes play at low sample rates with each knob at its end",
          "[csound][examples]") {
    std::vector<Part> parts;
    for (const TrackVersion& version : backend().examples())
        parts.push_back(version.part);
    for (const TextExample& example : examplesIn(backend().referenceText()))
        parts.push_back(example.part);
    for (const double sampleRate : {22050.0, 24000.0, 32000.0})
        for (const Part& part : parts)
            for (std::size_t knob = 0; knob < kKnobCount; ++knob)
                for (const double value : {part.knobs[knob].min, part.knobs[knob].max}) {
                    INFO(part.title << ", " << part.knobs[knob].label << " = " << value << ", "
                                    << sampleRate);
                    const auto instrument = load(part, sampleRate);
                    REQUIRE(instrument);
                    auto knobs = startValues(part);
                    knobs[knob] = value;
                    render(*instrument, eventsOf(part, 120.0, sampleRate), static_cast<int>(4 * sampleRate),
                           {512}, knobs);
                    CHECK_FALSE(instrument->failed());
                }
}

TEST_CASE("Each example instrument in the reference text passes the check", "[csound][reference]") {
    const std::vector<TextExample> examples = examplesIn(backend().referenceText());
    REQUIRE(examples.size() == 10);
    for (const TextExample& example : examples) {
        const CheckResult result = backend().check({.part = example.part});
        INFO(example.knobLine << "\n" << codeSection(example.part.code, "voice") << "\n-> " << result.error);
        CHECK(result.ok);
        CHECK(result.gain < 4.0);
    }
}

TEST_CASE("A reset is equal to a new load for the instruments in the reference text", "[csound][reference]") {
    for (const TextExample& example : examplesIn(backend().referenceText())) {
        INFO(example.knobLine);
        CHECK(resetEqualsLoad(example.part, 50003));
    }
}

TEST_CASE("The reference text names the rules, the variables and the building blocks",
          "[csound][reference]") {
    const std::string text = backend().referenceText();
    for (const char* word : {"VOICE",
                             "FX",
                             "RATES",
                             "TABLES",
                             "SLIDES",
                             "NOISE TEXTURES",
                             "LOOP",
                             "DRUMS",
                             "CLEAN SOUND",
                             "KNOBS",
                             "GRANULAR",
                             "BLOWN, BOWED AND PLUCKED",
                             "no audio files",
                             "iNote",
                             "iFreq",
                             "iVel",
                             "iDur",
                             "iBeat",
                             "kBeat",
                             "kK1 kK2 kK3 kK4",
                             "iK1 iK2 iK3 iK4",
                             "aL",
                             "aR"})
        CHECK_THAT(text, ContainsSubstring(word));
    // The building blocks that the prototype recommends.
    for (const char* opcode :
         {"vco2",    "oscili",     "poscil",   "foscili",  "pluck",    "mode",     "rand",    "pinkish",
          "noise",   "moogladder", "butterlp", "butterhp", "butterbp", "tone",     "linsegr", "expseg",
          "expsegr", "madsr",      "lfo",      "port",     "limit",    "reverbsc", "delayr",  "deltapi",
          "delayw",  "vdelay3",    "pan2",     "grain",    "grain3",   "fog",      "wgbow",   "wgflute",
          "wgclar",  "marimba",    "vibes",    "ftgenonce"})
        CHECK_THAT(text, ContainsSubstring("\n- " + std::string(opcode) + " ("));
    CHECK(std::regex_search(text, std::regex("\n- Functions of one value[^\n]* tanh,")));
    for (const unsigned char c : text)
        REQUIRE((c == '\n' || (c >= 0x20 && c < 0x7f)));
}
