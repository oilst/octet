// The names of the originals of the sound modules, and the request for the explanation of an example (F12).
#include "../../backends/csound/src/ModuleOrigins.h"
#include "../../backends/csound/src/OpcodeTable.h"
#include "ModuleParts.h"
#include "octet/core/ExplanationPrompt.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <string>

using namespace octet;
using namespace octet::test;

namespace {

bool contains(const std::string& text, std::string_view part) {
    return text.find(part) != std::string::npos;
}

std::vector<std::string> wordsOf(const std::vector<SoundModule>& modules) {
    std::vector<std::string> words;
    for (const SoundModule& module : modules)
        words.push_back(module.word);
    return words;
}

} // namespace

TEST_CASE("Each sound module has the name of its original (F12)", "[csound][modules]") {
    std::set<std::string_view> origins;
    for (const csound::ModuleOrigin& origin : csound::moduleOrigins()) {
        INFO(origin.opcode);
        CHECK(origins.insert(origin.opcode).second);
        CHECK_FALSE(origin.original.empty());
        CHECK_FALSE(origin.author.empty());
        CHECK_FALSE(origin.role.empty());
        CHECK_FALSE(origin.role.ends_with('.')); // it is a part of a line
    }
    std::set<std::string_view> modules;
    for (const csound::OpcodeRule& rule : csound::opcodeRules()) {
        using enum csound::OpcodeFamily;
        if (rule.family == module || rule.family == resonator || rule.family == moduleEffect)
            modules.insert(rule.name);
    }
    CHECK(origins == modules);
}

TEST_CASE("The backend finds the modules in the order of the code (F12)", "[csound][modules]") {
    const TrackCode code = {{"voice", "; syn_kick\naL syn_vcf iVel, iFreq, 3, 0.5, 0.5\n"
                                      "aL += syn_analog:a(iVel, iFreq, 7, 0.5, 0.5) /* res_fm */\n"
                                      "asyn_hat = aL\naL syn_vcf iVel, iFreq, 3, 0.5, 0.5\naR = aL"},
                            {"fx", "aL, aR fx_space aL, aR, 0.5, 0.5, 0.5"}};
    const auto modules = backend().modules(code);
    CHECK(wordsOf(modules) == std::vector<std::string>{"syn_vcf", "syn_analog", "fx_space"});
    CHECK(modules.back() == SoundModule{"fx_space", "Rings", "Mutable Instruments", "a reverb"});
    CHECK(describeModules(modules, backend().info().name) ==
          "Modules: Plaits, Rings (open source code by Mutable Instruments).");
    const TrackCode others = {{"fx", "aL, aR fx_echo aL, aR, 0.5, 0.5, 0.5, 1\n"
                                     "aL, aR fx_tape aL, aR, 0.4, 0.2, 0.5\n"
                                     "aL, aR fx_plate aL, aR, 6, 0.5"}}; // F10
    CHECK(describeModules(backend().modules(others), backend().info().name) ==
          "Modules: Beads (open source code by Mutable Instruments), ToTape8 (Airwindows), "
          "CloudSeed (Ghost Note Audio).");
    CHECK(backend().modules({}).empty());
    CHECK(backend().modules({{"voice", "aL = ((("}}).empty()); // the code does not play
}

TEST_CASE("The backend finds the module of each test part (F12)", "[csound][modules]") {
    for (const csound::OpcodeUsage& usage : moduleUsages()) {
        INFO(usage.name);
        CHECK(wordsOf(backend().modules(modulePart(usage).code)) == std::vector{std::string(usage.name)});
    }
}

TEST_CASE("The request for each example has its code, its knobs and its modules (F12)", "[csound][modules]") {
    Session session = makeNewSession("csound");
    for (TrackVersion& example : backend().examples()) {
        INFO(example.part.title);
        Track& track = session.tracks.front();
        track.versions = {example};
        track.currentVersion = 0;
        const std::string text = explanationRequest(session, track, backend());
        CHECK(contains(text, "The title is \"" + example.part.title + "\"."));
        CHECK(contains(text, "The code of the sound, for Csound:\n- voice: \""));
        for (const Knob& knob : example.part.knobs)
            CHECK(contains(text, "\"" + knob.label + "\", kK"));
        const auto modules = backend().modules(example.part.code);
        for (const SoundModule& module : modules)
            CHECK(contains(text, "- " + module.name + " by " + module.author));
        CHECK(modules.empty() == contains(text, "The sound uses no ready module."));
        CHECK(text.size() < 60'000);

        track.versions.front().origin = VersionOrigin::imported; // G2
        const std::string imported = explanationRequest(session, track, backend());
        CHECK_FALSE(contains(imported, "The title is"));
        CHECK_FALSE(contains(imported, example.prompt));
    }
}
