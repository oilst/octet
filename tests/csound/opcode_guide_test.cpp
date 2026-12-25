// Compiles each argument list of the reference text with Csound, so the text cannot teach a wrong call (B2).
#include "../../backends/csound/src/OpcodeGuide.h"
#include "../../backends/csound/src/OpcodeTable.h"
#include "CsoundTestSupport.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <set>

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
    const std::string error = backend().load(makeTestPart(voice + "aL = aval\naR = aval"), 120.0, {}).error;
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
