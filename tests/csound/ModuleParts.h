// Parts that play one sound module each (F8). The guide has the names of the arguments, and each name has one
// test value.
#pragma once
#include "../../backends/csound/src/OpcodeGuide.h"
#include "CsoundTestSupport.h"
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace octet::test {

inline bool isModule(const csound::OpcodeUsage& usage) {
    using enum csound::OpcodeFamily;
    return usage.family == module || usage.family == resonator || usage.family == moduleEffect;
}

inline std::vector<csound::OpcodeUsage> moduleUsages() {
    std::vector<csound::OpcodeUsage> result;
    for (const csound::OpcodeUsage& usage : csound::opcodeUsages())
        if (isModule(usage))
            result.push_back(usage);
    return result;
}

/// The names of the arguments, with the optional ones.
inline std::vector<std::string> argumentNames(std::string_view arguments) {
    std::vector<std::string> names(1);
    for (const char c : arguments) {
        if (c == ',')
            names.emplace_back();
        else if (c != ' ' && c != '[' && c != ']')
            names.back() += c;
    }
    return names;
}

/// A value from the middle of the range.
inline std::string usualValue(const std::string& name) {
    static const std::map<std::string, std::string> values = {
        {"kamp", "iVel"},   {"kfreq", "iFreq"}, {"asig", "asig"},     {"aL", "aL"},      {"aR", "aR"},
        {"ichord", "5"},    {"ipatch", "0"},    {"imodel", "0"},      {"karp", "12"},    {"kcutoff", "3"},
        {"kinterval", "7"}, {"kratio", "2"},    {"kformant", "800"},  {"kterrain", "3"}, {"kpitch", "5"},
        {"kfreeze", "0"},   {"kwarp", "0.1"},   {"kfeedback", "0.3"}, {"kdensity", "0.6"},
        {"krate", "8"},     {"ibank", "3"},     {"itape", "1"}};
    const auto found = values.find(name);
    return found == values.end() ? "0.5" : found->second;
}

/// Plays the module. A resonator gets a short noise, and an effect gets a saw with an envelope.
inline Part modulePart(const csound::OpcodeUsage& usage,
                       const std::function<std::string(const std::string&)>& valueOf = usualValue) {
    std::string arguments;
    for (const std::string& name : argumentNames(usage.arguments)) {
        std::string value = valueOf(name);
        if (usage.name == "fx_drift" && name == "ktime" && value == "0.5")
            value = "8"; // the shortest time of this reverb is 4 s
        arguments += (arguments.empty() ? "" : ", ") + value;
    }
    const bool isStereo = !usage.outputs.empty();
    const std::string call = (isStereo ? "aL, aR " : "aL ") + std::string(usage.name) + " " + arguments;
    const std::string saw = "aenv linsegr 0, 0.01, iVel, 0.05, 0\n";
    if (usage.family == csound::OpcodeFamily::moduleEffect)
        return makeTestPart(saw + "aL vco2 0.4, iFreq\naL = aL * aenv\naR = aL", call);
    std::string voice = saw;
    if (usage.family == csound::OpcodeFamily::resonator)
        voice += "kex expseg 1, 0.02, 0.001, 1, 0.001\nasig noise 0.5, 0\nasig = asig * kex\n";
    else if (usage.name == "lpgate")
        voice += "asig vco2 0.4, iFreq\n";
    voice += call + "\naL = aL * aenv\n" + (isStereo ? "aR = aR * aenv" : "aR = aL");
    return makeTestPart(voice);
}

} // namespace octet::test
