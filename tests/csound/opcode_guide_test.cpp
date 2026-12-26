// Compiles each argument list of the reference text with Csound, so the text cannot teach a wrong call (B2).
#include "../../backends/csound/src/OpcodeGuide.h"
#include "../../backends/csound/src/OpcodeTable.h"
#include "../../backends/csound/src/ReferenceText.h"
#include "KnobPageParts.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace octet;
using namespace octet::test;
using octet::csound::OpcodeUsage;
using octet::csound::opcodeUsages;

namespace {

/// One argument list. The arguments in brackets are optional.
struct Call {
    std::vector<std::string> required;
    std::vector<std::string> all;
};

Call readCall(std::string_view text) {
    Call call;
    bool optional = false;
    std::string word;
    const auto finish = [&] {
        if (!word.empty() && word != "...") {
            call.all.push_back(word);
            if (!optional)
                call.required.push_back(word);
        }
        word.clear();
    };
    for (const char c : text) {
        if (c == ',' || c == ' ' || c == '[' || c == ']') {
            finish();
            optional = c == '[' || (optional && c != ']');
        } else {
            word += c;
        }
    }
    finish();
    return call;
}

bool isNumber(const std::string& word) {
    return word.find_first_not_of("-.0123456789") == std::string::npos;
}

/// A variable with the rate that the name promises. The letter x means all rates, and an i output needs i
/// values everywhere.
std::string valueFor(const std::string& argument, char rateOfX, char outputRate) {
    if (isNumber(argument) || argument == "p3")
        return argument;
    if (argument == "imaxtime") // the guard accepts only a plain number
        return "1";
    const char highest = argument.front() == 'x' ? rateOfX : argument.front();
    REQUIRE(std::string("aki").find(highest) != std::string::npos);
    const char rate = outputRate == 'i' ? 'i' : highest;
    return std::string(1, rate) + "val";
}

std::string statement(const OpcodeUsage& usage, const std::vector<std::string>& arguments, char rateOfX,
                      const std::string& output) {
    std::string list;
    for (const std::string& argument : arguments)
        list +=
            (list.empty() ? "" : ", ") + valueFor(argument, rateOfX, output.empty() ? ' ' : output.front());
    const std::string name(usage.name);
    if (name == "ftgenonce")
        return output + " ftgenonce 0, 0, 1024, 7, 0, 1024, 1";
    if (name == "a" || name == "k" || usage.family == csound::OpcodeFamily::math || arguments.empty())
        return output + " = " + name + "(" + list + ")";
    return (output.empty() ? "" : output + " ") + name + " " + list;
}

/// The outputs that the text promises, for one rate of the arguments with the letter x.
std::vector<std::string> outputsOf(const OpcodeUsage& usage, char rateOfX) {
    const std::string text(usage.outputs);
    if (text == "none")
        return {""};
    if (text.starts_with("the rate of") || (text.empty() && usage.family == csound::OpcodeFamily::math))
        return {std::string(1, usage.arguments.starts_with("x") ? rateOfX : usage.arguments.front()) + "out"};
    if (text.empty())
        return {"aout"};
    if (text.starts_with("a") && text.find(',') != std::string::npos)
        return {text};
    std::vector<std::string> outputs;
    for (const char rate : {'a', 'k', 'i'})
        if ((" " + text + " ").find(std::string(" ") + rate + " ") != std::string::npos ||
            text.starts_with(std::string(1, rate) + ","))
            outputs.push_back(std::string(1, rate) + "out");
    REQUIRE_FALSE(outputs.empty());
    return outputs;
}

/// The compile error of a voice with this statement, or an empty text. The test values are not useful values,
/// for example there is no table 1. So an error at the start of the note has no meaning here.
std::string compile(const std::string& line, const std::string& name) {
    const bool isTap = name.starts_with("deltap");
    std::string voice = "ival = 1\nkval = 1\naval = a(kval)\n";
    if (isTap || name == "delayw")
        voice += "adum delayr 1\n";
    voice += line + "\n";
    if (isTap || name == "delayr")
        voice += "delayw aval\n";
    const bool isFx = csound::findOpcodeRule(name)->sections == csound::CodeSections::fx;
    const Part part = isFx ? makeTestPart("aL = 0\naR = 0", voice)
                           : makeTestPart(voice + "aL = aval\naR = aval");
    const std::string error = backend().load(part, 120.0, {}).error;
    const bool isStartError = error.starts_with("INIT ERROR") || error.starts_with("PERF ERROR") ||
                              error.find("invalid or runaway") != std::string::npos;
    return isStartError ? "" : error;
}

} // namespace

TEST_CASE("Each argument list in the reference text compiles", "[csound][reference]") {
    std::set<std::string_view> names;
    for (const OpcodeUsage& usage : opcodeUsages()) {
        CHECK(names.insert(usage.name).second);
        const Call call = readCall(usage.arguments);
        for (const char rateOfX : {'i', 'k', 'a'})
            for (const std::string& output : outputsOf(usage, rateOfX))
                for (const auto& arguments : {call.required, call.all}) {
                    if (rateOfX == 'a' && output == "kout")
                        continue; // a control output needs control values
                    const std::string line = statement(usage, arguments, rateOfX, output);
                    INFO(line);
                    CHECK(compile(line, std::string(usage.name)) == "");
                }
    }
}

TEST_CASE("The reference text gives the limits of random values and clicks", "[csound][reference]") {
    int found = 0;
    for (const OpcodeUsage& usage : opcodeUsages()) {
        const csound::OpcodeRule* rule = csound::findOpcodeRule(usage.name);
        REQUIRE(rule != nullptr);
        const std::vector<std::string> arguments = readCall(usage.arguments).all;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const std::string kind = arguments[i].substr(1);
            if (kind != "min" && kind != "max" && kind != "interval")
                continue;
            const csound::ArgumentRange* range = csound::rangeForArgument(*rule, static_cast<int>(i));
            if (range == nullptr)
                continue; // each value is safe, for example in "scale"
            INFO(usage.name << " " << arguments[i]);
            CHECK(usage.note.find(std::to_string(static_cast<int>(range->high))) != std::string_view::npos);
            ++found;
        }
    }
    CHECK(found == 9); // random, randomh, randomi and rspline have two, mpulse has one
}

TEST_CASE("The interval that the text recommends gives one click for each note", "[csound][reference]") {
    const Part part = makeTestPart("aL mpulse 1, 60\naR = aL");
    const auto instrument = load(part);
    REQUIRE(instrument);
    const Stereo audio =
        render(*instrument, {{0, 60, 0.8F, 1.0}, {24000, 60, 0.8F, 1.0}}, 72000, {512}, startValues(part));
    CHECK(std::ranges::count_if(audio.left, [](float sample) { return std::abs(sample) > 0.01F; }) == 2);
    CHECK(
        backend().load(makeTestPart("aL mpulse 1, 100\naR = aL"), 120.0, {}).error.find("from 0.001 to 60") !=
        std::string::npos);
}

TEST_CASE("The text about the sound modules is short and complete", "[csound][reference]") { // F9
    const std::string text = csound::makeReferenceText();
    CHECK(text.size() <= 62'500);
    std::set<std::string> modules;
    for (const csound::OpcodeRule& rule : csound::opcodeRules()) {
        using enum csound::OpcodeFamily;
        if (rule.family != module && rule.family != resonator && rule.family != moduleEffect)
            continue;
        const std::string name(rule.name);
        modules.insert(name);
        INFO(name);
        const std::size_t start = text.find("\n- " + name + " (");
        REQUIRE(start != std::string::npos);
        // The list of the 32 patches needs more place.
        CHECK(text.find('\n', start + 1) - start <= (name == "syn_sixfm" ? 750 : 500));
    }
    CHECK(modules.size() == 47);
    // Each name with the prefix of a module is a module.
    static const std::regex names(R"(\b((syn|res|fx)_[a-z]+)\b)");
    for (std::sregex_iterator found(text.begin(), text.end(), names), end; found != end; ++found) {
        INFO((*found)[1]);
        CHECK(modules.contains((*found)[1]));
    }
    // The author asks that nobody uses these names for other products.
    for (const char* original :
         {"Mutable", "Plaits", "Elements", "Rings", "Clouds", "Beads", "Warps", "Gillet",
          "Eurorack", "Airwindows", "ToTape", "Mackity", "Galactic", "Verbity",
          "CloudSeed", "Ghost Note"})
        CHECK(text.find(original) == std::string::npos);
}

TEST_CASE("The reference text can be without the sound modules", "[csound][reference]") { // F9
    const std::string text = makeCsoundBackend({.modules = false})->referenceText();
    for (const char* word : {"syn_", "res_", "fx_", "lpgate", "SOUND SOURCE", "module"})
        CHECK(text.find(word) == std::string::npos);
    CHECK(text.size() < csound::makeReferenceText().size() - 15'000);
}

namespace {

/// A piece of code in the rules of the reference text, and a track that uses it.
struct CodePiece {
    std::string text; // as it is in the reference text
    std::string voice;
    std::string fx = "";
};

const std::vector<CodePiece>& codePieces() {
    static const std::string tone = "aL oscili 0.2, iFreq\n";
    static const std::string end = "aR = aL";
    static const std::vector<CodePiece> pieces = {
        {"p3 = 0.4", "p3 = 0.4\n" + tone + end},
        {"p3 = 0.1 + iK6", "p3 = 0.1 + iK6\n" + tone + end},
        {"oscili:k(0.01, 5)", "aL oscili 0.2, iFreq * (1 + oscili:k(0.01, 5))\n" + end},
        {"aenv linsegr 0, 0.005, 1, 0.1, 0",
         "aenv linsegr 0, 0.005, 1, 0.1, 0\n" + tone + "aL = aL * aenv\n" + end},
        {"(kx > 0 ? a1 : a(0))", "kx = kK1\na1 oscili 0.2, iFreq\naL = (kx > 0 ? a1 : a(0))\n" + end},
        {"kx init 0", "kx init 0\nkx = kx + 1\n" + tone + "aL = aL * (kx > 5 ? 1 : 0)\n" + end},
        {"asig butterlp asig, 900", "asig vco2 0.2, iFreq\nasig butterlp asig, 900\naL = asig\n" + end},
        {"asig = butterlp(asig, 900)", "asig vco2 0.2, iFreq\nasig = butterlp(asig, 900)\naL = asig\n" + end},
        {"iK5 + 0.002", "aenv linsegr 0, iK5 + 0.002, 1, 0.1, 0\n" + tone + "aL = aL * aenv\n" + end},
        {"iR = 300 + 4000 * rnd(1)",
         "iR = 300 + 4000 * rnd(1)\nasig vco2 0.2, iFreq\naL butterlp asig, iR\n" + end},
        {"kr1 rspline 0.3, 1, 0.2, 1 and then kr1 * 4000",
         "kr1 rspline 0.3, 1, 0.2, 1\nasig vco2 0.2, iFreq\naL zdf_2pole asig, kr1 * 4000, 0.7\n" + end},
        {"itop = (sr < 45000 ? sr * 0.35 : 16000) and then kcut limit kK13 * 4, 20, itop",
         "asig vco2 0.2, iFreq\nitop = (sr < 45000 ? sr * 0.35 : 16000)\nkcut limit kK13 * 4, 20, itop\n"
         "aL zdf_2pole asig, kcut, 0.7\n" +
             end},
        {"kdrive = 1 + 9 * kK9 and then aL = tanh(aL * kdrive) / (1 + 2 * kK9)", tone + end,
         "kdrive = 1 + 9 * kK9\naL = tanh(aL * kdrive) / (1 + 2 * kK9)\naR = aL"},
        {"kbend linseg -5, 0.1, 0 and then iFreq * semitone(kbend)",
         "kbend linseg -5, 0.1, 0\naL oscili 0.2, iFreq * semitone(kbend)\n" + end},
        {"phasor and loopseg with the rate 1 / kBeat", tone + end,
         "kphase phasor 1 / kBeat\nkenv loopseg 1 / kBeat, 0, 0, 0, 0.1, 1, 0.9, 0\n"
         "aL = aL * (kphase + kenv)\naR = aL"},
    };
    return pieces;
}

} // namespace

TEST_CASE("Each piece of code in the rules of the reference text plays (B2, F7)", "[csound][reference]") {
    const std::string text = backend().referenceText();
    for (const CodePiece& piece : codePieces()) {
        INFO(piece.text);
        CHECK(text.find(piece.text) != std::string::npos);
        Part part = makeTestPart16(piece.voice, piece.fx);
        part.knobs[12] = testKnob(80, 5000, 600);
        const LoadResult result = backend().load(part, 120.0, {});
        CHECK(result.error == "");
        REQUIRE(result.instrument);
        const Stereo audio = render(*result.instrument, eventsOf(part), 48000, {512}, startValues(part));
        CHECK_FALSE(result.instrument->failed());
        CHECK(extremesOf(audio).peak > 0.01);
        CHECK(extremesOf(audio).peak < 1.0);
    }
    // The text calls these wrong. The first line of a table has the form of its opcode.
    CHECK(text.find("Wrong: p3 = 0.1 + kK6.") != std::string::npos);
    CHECK(load(makeTestPart16("p3 = 0.1 + kK6\naL oscili 0.2, iFreq\naR = aL")) == nullptr);
    CHECK(text.find("Do not write iR random 300, 4300.") != std::string::npos);
    CHECK(load(makeTestPart16("iR random 300, 4300\naL oscili 0.2, iR\naR = aL")) == nullptr);
}

TEST_CASE("Each table in the reference text compiles", "[csound][reference]") {
    const std::string text = backend().referenceText();
    std::istringstream lines(text.substr(text.find("Useful lines:\n") + 14));
    int found = 0;
    for (std::string line; std::getline(lines, line) && line.starts_with("  0, 0, "); ++found) {
        const std::string arguments = line.substr(2, line.find(" (") - 2);
        INFO(arguments);
        const LoadResult result = backend().load(
            makeTestPart("itab ftgenonce " + arguments +
                         "\naL = table:a(phasor(iFreq), itab, 1) * 0.1\naR = aL"),
            120.0, {});
        CHECK(result.error == "");
    }
    CHECK(found == 6);
}
