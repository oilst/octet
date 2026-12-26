// The built-in examples (B3) and the reference text for the model (B2, C6, C7).
#include "../../backends/csound/src/ReferenceText.h"
#include "../../core/src/composition.h"
#include "AllocationWatch.h"
#include "KnobPageParts.h"
#include "octet/core/GenerationPrompt.h"
#include "octet/core/Preset.h"
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <regex>
#include <set>
#include <string>
#include <vector>

using namespace octet;
using namespace octet::test;
using Catch::Matchers::ContainsSubstring;

namespace {

constexpr const char* kTechniqueText =
    "\nThese examples show only a technique. A track also needs the sixteen knobs.\n";

/// Reads the four lines with the knobs of an example: "Texture: kK1 Tune 0.6 to 1.6 (x), 1; kK2 ...".
KnobList knobsIn(const std::string& lines) {
    static const std::regex knob(
        R"((\w+): |kK(\d+) ([^;\n]*?) (-?[\d.]+) to (-?[\d.]+)(?: \(([^)]*)\))?, (-?[\d.]+)(?=;|\n|$))");
    KnobList knobs(kKnobCount);
    std::size_t index = 0;
    for (std::sregex_iterator it(lines.begin(), lines.end(), knob); it != std::sregex_iterator(); ++it) {
        if ((*it)[1].matched) { // the name of a knob page
            CHECK((*it)[1] == std::string(name(pageOfKnob(static_cast<int>(index)))));
            continue;
        }
        REQUIRE(index < knobs.size());
        CHECK(std::stoul((*it)[2]) == index + 1);
        const double value = std::stod((*it)[7]);
        knobs[index++] = {(*it)[3], std::stod((*it)[4]), std::stod((*it)[5]), value, value, (*it)[6]};
    }
    REQUIRE(index == knobs.size());
    return knobs;
}

/// Reads the complete examples from the text in the same way as a model: knobs, voice code, effect code. The
/// text has no notes, so these come from the recipes.
std::vector<Part> examplesIn(const std::string& text) {
    static const std::regex example(
        R"(\n(Texture: [^\n]*\nShape: [^\n]*\nEffects: [^\n]*\nFilter: [^\n]*)\nvoice:\n([\s\S]*?)\nfx:\n([\s\S]*?)\n(?=\n|$))");
    const std::vector<csound::Recipe> recipes = csound::referenceRecipes();
    std::vector<Part> found;
    for (std::sregex_iterator it(text.begin(), text.end(), example); it != std::sregex_iterator(); ++it) {
        Part part = makeTestPart((*it)[2], (*it)[3]);
        const Part& recipe = recipes.at(found.size()).part;
        part.title = recipe.title;
        part.notes = recipe.notes;
        part.pitched = recipe.pitched;
        part.knobs = knobsIn((*it)[1]);
        found.push_back(part);
    }
    return found;
}

/// The short examples in the text with or without the sound modules (F9).
std::vector<csound::Recipe> techniquesOf(bool modules) {
    std::vector<csound::Recipe> recipes = csound::techniqueExamples();
    std::erase_if(recipes, [&](const csound::Recipe& recipe) {
        return modules ? recipe.isReplacedByModules : recipe.usesModules;
    });
    return recipes;
}

/// The same for the short examples of a technique. They have a voice, and some have an effect.
std::vector<Part> techniquesIn(const std::string& text, bool modules = true) {
    static const std::regex example(R"(\nvoice:\n([\s\S]*?)\n(?:fx:\n([\s\S]*?)\n)?(?=\n|$))");
    const std::string rest = text.substr(text.find(kTechniqueText));
    const std::vector<csound::Recipe> recipes = techniquesOf(modules);
    std::vector<Part> found;
    for (std::sregex_iterator it(rest.begin(), rest.end(), example); it != std::sregex_iterator(); ++it) {
        Part part = makeTestPart((*it)[1], (*it)[2]);
        const Part& recipe = recipes.at(found.size()).part;
        part.title = recipe.title;
        part.notes = recipe.notes;
        part.pitched = recipe.pitched;
        found.push_back(part);
    }
    return found;
}

std::vector<Part> exampleParts() {
    std::vector<Part> parts;
    for (const TrackVersion& version : backend().examples())
        parts.push_back(version.part);
    return parts;
}

std::vector<Part> allTextParts() {
    std::vector<Part> parts = examplesIn(backend().referenceText());
    for (const csound::Recipe& example : csound::techniqueExamples())
        parts.push_back(example.part);
    return parts;
}

std::vector<Part> examplesAndRecipes() {
    std::vector<Part> parts = exampleParts();
    for (const csound::Recipe& recipe : csound::referenceRecipes())
        parts.push_back(recipe.part);
    return parts;
}

const Part& exampleAt(std::size_t index) {
    static const std::vector<Part> parts = exampleParts();
    return parts.at(index);
}

/// The loudest 50 ms of the audio.
double loudestWindow(const Stereo& audio) {
    constexpr std::size_t kWindow = 2400;
    double loudest = 0.0;
    for (std::size_t start = 0; start + kWindow <= audio.left.size(); start += kWindow) {
        double sum = 0.0;
        for (std::size_t i = start; i < start + kWindow; ++i)
            sum += static_cast<double>(audio.left[i]) * audio.left[i] +
                   static_cast<double>(audio.right[i]) * audio.right[i];
        loudest = std::max(loudest, std::sqrt(sum / (2.0 * kWindow)));
    }
    return loudest;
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

TEST_CASE("All examples pass the check with sixteen audible knobs and the stored gain",
          "[csound][examples]") {
    for (const TrackVersion& version : backend().examples()) {
        const CheckResult result = backend().check({.part = version.part});
        INFO(version.part.title << ": " << result.error);
        REQUIRE(version.part.knobs.hasPages());
        CHECK(result.ok);
        CHECK(knobEffects(version.part, result) == "");
        CHECK(version.part.gain == Catch::Approx(result.gain).epsilon(0.03));
        CHECK(result.cpuLoad < 0.2);
    }
}

TEST_CASE("The knobs of the examples and the recipes are in their usual places (F7)",
          "[csound][examples][reference]") {
    for (const Part& part : examplesAndRecipes()) {
        INFO(part.title);
        const KnobList& knobs = part.knobs;
        std::set<std::string> labels;
        for (const Knob& knob : knobs) {
            INFO(knob.label);
            CHECK(knob.label.size() <= 12);
            CHECK(labels.insert(knob.label).second); // the host then shows no knob page in the name
            CHECK((knob.unit.empty() || isUnitOfAnswer(knob.unit)));
            CHECK(knob.min <= knob.value);
            CHECK(knob.value <= knob.max);
            if (knob.unit == "%")
                CHECK(knob.max <= 1.0);
        }
        const std::set<std::string> cutoffs = {"Cutoff", "Tone", "Bright"};
        CHECK(cutoffs.contains(knobs[12].label));
        CHECK(knobs[12].unit == "Hz");
        CHECK(knobs[13].label == "Reso");
        if (part.pitched)
            CHECK(knobs[4].label == "Attack");
        const std::set<std::string> firstEffects = {"Drive", "Chorus", "Tremolo"};
        CHECK(firstEffects.contains(knobs[8].label));

        // Texture and Shape are in the voice, and Effects in fx. Only a synthesizer in fx has all of them
        // there.
        const std::string voice = codeSection(part.code, "voice");
        const std::string fx = codeSection(part.code, "fx");
        const auto uses = [](const std::string& code, std::size_t knob) {
            return std::regex_search(code, std::regex("\\b[ik]K" + std::to_string(knob + 1) + "\\b"));
        };
        for (std::size_t knob = 0; knob < knobs.size(); ++knob) {
            INFO(knobs[knob].label);
            const bool isFilter = knob >= 12;
            CHECK((uses(voice, knob) || uses(fx, knob)));
            if (part.title == "Glide" || isFilter)
                continue;
            CHECK(uses(voice, knob) == (knob < 8));
            CHECK(uses(fx, knob) == (knob >= 8));
        }
        CHECK_FALSE(std::regex_search(fx, std::regex("\\biK")));
    }
}

/// F7: a user can turn each knob from its minimum to its maximum. The engine has a limiter for each track, so
/// a peak above 1 does not clip. See also the test with the engine in render_test.cpp.
namespace {

/// No knob makes the example silent, broken or much louder (F7). Each example has its own test, so that they
/// run at the same time.
void requireGoodKnobs(const Part& part) {
    constexpr int kLength = 11 * 48000; // four bars, a long release and the reverb
    const auto events = eventsOf(part);
    const auto play = [&](const std::array<double, kKnobCount>& knobs) {
        const auto instrument = load(part);
        REQUIRE(instrument);
        Stereo audio = render(*instrument, events, kLength, {512}, knobs);
        CHECK_FALSE(instrument->failed());
        for (const auto* channel : {&audio.left, &audio.right})
            CHECK(std::ranges::all_of(*channel, [](float sample) { return std::isfinite(sample); }));
        return audio;
    };
    const double normal = loudestWindow(play(startValues(part)));
    INFO(part.title);
    for (std::size_t knob = 0; knob < part.knobs.size(); ++knob)
        for (const double position : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            INFO(part.knobs[knob].label << " at " << position);
            auto knobs = startValues(part);
            knobs[knob] = part.knobs[knob].fromNormalised(position);
            const Stereo audio = play(knobs);
            CHECK(loudestWindow(audio) > 0.1 * normal);
            CHECK(loudestWindow(audio) < 2.0 * normal);
            CHECK(extremesOf(audio).peak * part.gain < 1.3);
        }
    for (const double position : {0.0, 1.0}) {
        INFO("all knobs at " << position);
        auto knobs = startValues(part);
        for (std::size_t knob = 0; knob < part.knobs.size(); ++knob)
            knobs[knob] = part.knobs[knob].fromNormalised(position);
        const Stereo audio = play(knobs);
        CHECK(loudestWindow(audio) > 0.05 * normal);
        CHECK(extremesOf(audio).peak * part.gain < 4.0); // only the limiter turns it down
    }
}

} // namespace

TEST_CASE("Each knob of House kit keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("House kit"));
}
TEST_CASE("Each knob of Disco bass keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("Disco bass"));
}
TEST_CASE("Each knob of Dub chords keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("Dub chords"));
}
TEST_CASE("Each knob of Glass bells keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("Glass bells"));
}
TEST_CASE("Each knob of Grain cloud keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("Grain cloud"));
}
TEST_CASE("Each knob of Wood harp keeps its level", "[csound][examples]") { // F7
    requireGoodKnobs(example("Wood harp"));
}

TEST_CASE("The sounds of the examples pass the check with the test pattern (F4)", "[csound][examples]") {
    for (TrackVersion& version : backend().examples()) {
        setPattern(version, makeTestPattern(version.part.pitched, version.part.scale));
        const CheckResult result = backend().check({.part = version.part});
        INFO(version.part.title << ": " << result.error);
        CHECK(result.ok);
        CHECK(knobEffects(version.part, result) == "");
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
        CHECK(knobEffects(part, result) == "");
    }
}

TEST_CASE("The slowest blocks of all examples and recipes have a good margin", "[csound][examples]") {
    if (!AllocationWatch::kWorks)
        SKIP("Code with a sanitizer is too slow for this measurement.");
    std::vector<Part> parts = exampleParts();
    for (const Part& part : allTextParts())
        parts.push_back(part);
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
    std::vector<Part> parts = exampleParts();
    for (const Part& part : allTextParts())
        parts.push_back(part);
    for (const double sampleRate : {22050.0, 24000.0, 32000.0})
        for (const Part& part : parts)
            for (std::size_t knob = 0; knob < part.knobs.size(); ++knob)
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

TEST_CASE("The complete examples in the reference text pass the check with sixteen audible knobs (F7)",
          "[csound][reference]") {
    const std::vector<Part> examples = examplesIn(backend().referenceText());
    const std::vector<csound::Recipe> recipes = csound::referenceRecipes();
    REQUIRE(examples.size() == 5);
    REQUIRE(recipes.size() == 5);
    for (std::size_t i = 0; i < examples.size(); ++i) {
        const Part& part = examples[i];
        CHECK(part.knobs == recipes[i].part.knobs); // the text loses no digit and no unit
        const CheckResult result = backend().check({.part = part});
        INFO(part.title << "\n" << codeSection(part.code, "voice") << "\n-> " << result.error);
        CHECK(result.ok);
        CHECK(knobEffects(part, result) == "");
        CHECK(result.gain < 4.0);
    }
}

TEST_CASE("The examples of a technique play and have no knob (F7)", "[csound][reference]") {
    const bool modules = GENERATE(true, false); // F9
    const std::string text = csound::makeReferenceText(modules);
    REQUIRE_THAT(text, ContainsSubstring(kTechniqueText));
    const std::vector<Part> examples = techniquesIn(text, modules);
    const std::vector<csound::Recipe> recipes = techniquesOf(modules);
    REQUIRE(recipes.size() == (modules ? 12 : 6));
    REQUIRE(examples.size() == recipes.size());
    static const std::regex knobVariable("\\b[ik]K\\d+\\b");
    for (std::size_t i = 0; i < examples.size(); ++i) {
        const Part& part = examples[i];
        CHECK(part.code == recipes[i].part.code); // the text has the voice and the effect
        const std::string voice = codeSection(part.code, "voice");
        const CheckResult result = backend().check({.part = part});
        INFO(part.title << "\n" << voice << "\n-> " << result.error);
        // Code with a sanitizer is more than ten times slower, so the check can refuse the load of a part.
        if (AllocationWatch::kWorks || result.error.find("too much processor time") == std::string::npos) {
            CHECK(result.ok);
            CHECK(result.gain < 4.0);
        }
        for (const CodeSection& section : part.code)
            CHECK_FALSE(std::regex_search(section.text, knobVariable));
        CHECK(voice.find("tanh") == std::string::npos); // the rules put the drive into fx
    }
}

TEST_CASE("Equal hits of the hand drum in the reference text have almost the same level",
          "[csound][reference]") {
    // The rules say why: with only a noise burst as the input, each hit has a random level.
    const Part part = csound::techniqueExamples().front().part;
    REQUIRE(part.title == "Hand drum");
    const auto instrument = load(part);
    REQUIRE(instrument);
    constexpr int kHit = 36000;
    std::vector<NoteEvent> events;
    for (int i = 0; i < 16; ++i)
        events.push_back({i * kHit, 48, 0.9F, 0.5});
    const Stereo audio = render(*instrument, events, 16 * kHit, {512}, startValues(part));
    double lowest = INFINITY;
    double highest = 0.0;
    for (int i = 0; i < 16; ++i) {
        const double level = rms(audio.left, i * kHit, kHit);
        lowest = std::min(lowest, level);
        highest = std::max(highest, level);
    }
    INFO(lowest << " to " << highest);
    CHECK(lowest > 0.01);
    CHECK(highest < 1.6 * lowest); // 4 dB
}

TEST_CASE("The parts of the tests with 16 knobs are the recipes (F7)", "[csound][reference][knob-pages]") {
    // The files have more notes. An equal sound makes each test of these parts a test of the text for the
    // model.
    std::size_t found = 0;
    for (const csound::Recipe& recipe : csound::referenceRecipes())
        for (const Part& part : knobPageParts())
            if (part.code == recipe.part.code) {
                INFO(part.title);
                CHECK(part.knobs == recipe.part.knobs);
                CHECK(part.pitched == recipe.part.pitched);
                ++found;
            }
    CHECK(found == 5);
}

TEST_CASE("A fast change of a knob gives no click in the examples", "[csound][examples]") { // F6
    // The recipes have the same test in knob_pages_test.cpp. A larger grain size starts more grains, so the
    // sound itself jumps.
    Part part = exampleAt(GENERATE(range(0U, 6U)));
    for (const int pitch : {36, 60}) { // a filter clicks most with a low note
        if (part.pitched) // the same sustained tone for all, because a strong attack would hide a click
            part.notes = {{0.0, 1.0, pitch, 0.9},
                          {1.0, 1.0, pitch, 0.9},
                          {2.0, 1.0, pitch, 0.9},
                          {3.0, 1.0, pitch, 0.9}};
        else if (pitch != 36)
            continue;
        for (std::size_t knob = 0; knob < part.knobs.size(); ++knob) {
            INFO(part.title << ", " << part.knobs[knob].label << ", MIDI " << pitch);
            CHECK(clickFactor(part, knob) < (part.knobs[knob].label == "Grain size" ? 6.0 : 3.5));
        }
    }
}

TEST_CASE("No butter filter of the examples and the recipes has a cutoff or a bandwidth that moves",
          "[csound][examples][reference]") { // F6
    // The noise of a hat or of steam hides a click from the measurement above, but a model copies the code.
    for (const char* code : {"asig butterhp anz * aenv, kK3", "asig = butterhp(anz * aenv, kK3)",
                             "asig = butterhp:a(anz * aenv, a(kK3))", "asig butterlp asig, acut",
                             "asig butterbp asig, 500, kK3 * 0.6"})
        CHECK(movingFilters(code) == 1); // so this test can see each form
    CHECK(movingFilters("asig butterbp asig * kenv, iFreq * 2, iK3") == 0);
    CHECK(movingFilters("asig = butterhp(anz * (1 - kK4), 6500) * aenv") == 0);
    std::vector<Part> parts = examplesAndRecipes();
    for (const csound::Recipe& example : csound::techniqueExamples())
        parts.push_back(example.part);
    for (const Part& part : parts)
        for (const CodeSection& section : part.code) {
            INFO(part.title << ": " << section.text);
            CHECK(movingFilters(section.text) == 0);
        }
}

TEST_CASE("The filters for a moving cutoff keep the sound of the butter filters",
          "[csound][examples][reference]") { // F6
    static const std::regex highPass(R"(zdf_2pole ([^\n]*), 0\.7071, 1(?=\n|$))");
    static const std::regex lowPass(R"(zdf_2pole ([^\n]*), 0\.7071(?=\n|$))");
    const auto play = [](const Part& part, std::size_t knob, double value) {
        const auto instrument = load(part);
        REQUIRE(instrument);
        auto knobs = startValues(part);
        knobs[knob] = value;
        return render(*instrument, eventsOf(part), 2 * 48000, {512}, knobs);
    };
    int found = 0;
    for (const Part& part : examplesAndRecipes()) {
        Part butter = part;
        for (CodeSection& section : butter.code)
            section.text = std::regex_replace(std::regex_replace(section.text, highPass, "butterhp $1"),
                                              lowPass, "butterlp $1");
        if (butter == part)
            continue;
        ++found;
        for (std::size_t knob = 0; knob < part.knobs.size(); ++knob)
            for (const double value : {part.knobs[knob].min, part.knobs[knob].max}) {
                INFO(part.title << ", " << part.knobs[knob].label << " " << value);
                const Stereo expected = play(butter, knob, value);
                const Stereo audio = play(part, knob, value);
                Stereo difference = audio;
                for (std::size_t i = 0; i < audio.left.size(); ++i) {
                    difference.left[i] -= expected.left[i];
                    difference.right[i] -= expected.right[i];
                }
                CHECK(extremesOf(difference).peak < 0.0001 * extremesOf(expected).peak);
            }
    }
    CHECK(found == 5); // three examples and two recipes
}

TEST_CASE("A reset is equal to a new load for the instruments in the reference text", "[csound][reference]") {
    for (const Part& part : allTextParts()) {
        INFO(part.title);
        CHECK(resetEqualsLoad(part, 50003));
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
                             "kK1 to kK16",
                             "iK1 to iK16",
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
    for (const char* old : {"four knobs)", "to kK4 (", "iK1 to iK4", "exactly four", "Leave \"fx\" empty"})
        CHECK(text.find(old) == std::string::npos); // F7
    CHECK(std::regex_search(text, std::regex("\n- Functions of one value[^\n]* tanh,")));
    for (const unsigned char c : text)
        REQUIRE((c == '\n' || (c >= 0x20 && c < 0x7f)));
}
