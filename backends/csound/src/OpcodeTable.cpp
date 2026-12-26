#include "OpcodeTable.h"
#include "csound.h"
#include "csound_misc.h"
#include <algorithm>
#include <array>
#include <cstdarg>
#include <unordered_map>
#include <unordered_set>

namespace octet::csound {
namespace {

using enum OpcodeFamily;

// Csound does not check most arguments. A test with random arguments and an address sanitizer found opcodes
// that read outside their memory or never return. The guard keeps the arguments of these opcodes in a safe
// range. Opcodes that stay unsafe in a safe range are not on the list.
constexpr std::array kRanges = {
    ArgumentRange{'A', -1000.0, 1000.0},   // amplitude, ratio, index
    ArgumentRange{'B', 0.0, 10.0},         // octaves
    ArgumentRange{'C', 1.0, 20000.0},      // cutoff frequency
    ArgumentRange{'D', 0.0005, 10.0},      // delay memory in seconds
    ArgumentRange{'d', 0.0, 10.0},         // delay time in seconds
    ArgumentRange{'e', 0.02, 3.8},         // time of an echo in seconds
    ArgumentRange{'E', 1.0, 2000.0},       // grains per second that change in small steps
    ArgumentRange{'F', -20000.0, 20000.0}, // oscillator frequency
    ArgumentRange{'f', -2000.0, 2000.0},   // shift of all partials in Hz
    ArgumentRange{'G', 1.0, 200.0},        // overlapping grains
    ArgumentRange{'g', 0.4, 50.0},         // grains per second of a module
    ArgumentRange{'H', 1.0, 500.0},        // harmonics or particles
    ArgumentRange{'h', 0.3, 20.0},         // time of a hall in seconds
    ArgumentRange{'K', 0.0, 10.0},         // number of a chord
    ArgumentRange{'L', 0.01, 2000.0},      // grains per second
    ArgumentRange{'M', 0.05, 10000.0},     // delay in milliseconds
    ArgumentRange{'m', 0.0, 3.8},          // position in the memory of a module in seconds
    ArgumentRange{'N', 1.0, 32.0},         // filter stages
    ArgumentRange{'P', 20.0, 12000.0},     // pitch of a physical model
    ArgumentRange{'p', 1.0, 30.0},         // time of a plate reverb in seconds
    ArgumentRange{'Q', -10.0, 10.0},       // speed of the read position
    ArgumentRange{'R', 0.0005, 2.0},       // grain length in seconds
    ArgumentRange{'r', 0.01, 3.0},         // grain length of a module in seconds
    ArgumentRange{'S', -1.0, 1.0},         ArgumentRange{'T', 0.001, 60.0}, // seconds
    ArgumentRange{'t', 4.0, 30.0},         // time of a very long reverb in seconds
    ArgumentRange{'U', 0.0, 1.0},          ArgumentRange{'V', 0.0, 100.0},  // vibrato frequency
    ArgumentRange{'X', 0.001, 100.0},                                       // transposition
    ArgumentRange{'Z', -1.0, 0.0}, // an option that must keep its default value
};

constexpr std::array kRules = {
    OpcodeRule{"vco2", oscillator, "AF...."},
    OpcodeRule{"oscil", oscillator, "AF.."},
    OpcodeRule{"oscili", oscillator, "AF.."},
    OpcodeRule{"oscil3", oscillator, "AF.."},
    OpcodeRule{"poscil", oscillator, "AF..", "oscili"},
    OpcodeRule{"poscil3", oscillator, "AF..", "oscil3"},
    OpcodeRule{"foscil", oscillator, "AFAAA.."},
    OpcodeRule{"foscili", oscillator, "AFAAA.."},
    OpcodeRule{"buzz", oscillator, "AFH.."},
    OpcodeRule{"gbuzz", oscillator, "AFHHA.."},
    OpcodeRule{"mpulse", oscillator, "AT."},
    OpcodeRule{"lfo", oscillator, "AF."},
    OpcodeRule{"phasor", oscillator, "F."},
    OpcodeRule{"hsboscil", oscillator, "AAAP..N."},

    OpcodeRule{"rand", noise, "A..."},
    OpcodeRule{"randh", noise, "AF..."},
    OpcodeRule{"randi", noise, "AF..."},
    OpcodeRule{"random", noise, "AA"},
    OpcodeRule{"randomh", noise, "AAF.."},
    OpcodeRule{"randomi", noise, "AAF.."},
    OpcodeRule{"rnd", noise, "."},
    OpcodeRule{"birnd", noise, "."},
    OpcodeRule{"noise", noise, "AS"},
    OpcodeRule{"pinkish", noise, "A...."},
    OpcodeRule{"dust", noise, "AL"},
    OpcodeRule{"dust2", noise, "AL"},
    OpcodeRule{"gauss", noise, "A"},
    OpcodeRule{"unirand", noise, "A"},
    OpcodeRule{"trirand", noise, "A"},
    OpcodeRule{"linrand", noise, "A"},
    OpcodeRule{"exprand", noise, "A"},
    OpcodeRule{"jitter", noise, "AVV"},
    OpcodeRule{"jspline", noise, "AVV"},
    OpcodeRule{"rspline", noise, "AAVV"},

    OpcodeRule{"line", envelope, "..."},
    OpcodeRule{"linseg", envelope, ".*"},
    OpcodeRule{"linsegr", envelope, ".*"},
    OpcodeRule{"linsegb", envelope, ".*"},
    OpcodeRule{"expon", envelope, "..."},
    OpcodeRule{"expseg", envelope, ".*"},
    OpcodeRule{"expsegr", envelope, ".*"},
    OpcodeRule{"expsegb", envelope, ".*"},
    OpcodeRule{"expsega", envelope, ".*"},
    OpcodeRule{"cosseg", envelope, ".*"},
    OpcodeRule{"cossegr", envelope, ".*"},
    OpcodeRule{"transeg", envelope, ".*"},
    OpcodeRule{"transegr", envelope, ".*"},
    OpcodeRule{"adsr", envelope, "....."},
    OpcodeRule{"madsr", envelope, "......"},
    OpcodeRule{"xadsr", envelope, "....."},
    OpcodeRule{"mxadsr", envelope, "......"},
    OpcodeRule{"linen", envelope, "...."},
    OpcodeRule{"linenr", envelope, "...."},
    OpcodeRule{"oscil1", envelope, ".AT."},
    OpcodeRule{"oscil1i", envelope, ".AT."},

    OpcodeRule{"port", control, ".T."},
    OpcodeRule{"portk", control, ".T."},
    OpcodeRule{"tonek", control, "..."},
    OpcodeRule{"atonek", control, "..."},
    OpcodeRule{"lag", control, "..."},
    OpcodeRule{"lagud", control, "...."},
    OpcodeRule{"lineto", control, ".."},
    OpcodeRule{"tlineto", control, "..."},
    OpcodeRule{"samphold", control, "...."},
    OpcodeRule{"limit", control, "..."},
    OpcodeRule{"mirror", control, "AAA"},
    OpcodeRule{"wrap", control, "AAA"},
    OpcodeRule{"metro", control, "F."},
    OpcodeRule{"trigger", control, "..."},
    OpcodeRule{"changed", control, ".*"},
    OpcodeRule{"changed2", control, ".*"},
    OpcodeRule{"ntrpol", control, "....."},
    OpcodeRule{"scale", control, "....."},
    OpcodeRule{"expcurve", control, ".."},
    OpcodeRule{"logcurve", control, ".."},
    OpcodeRule{"gainslider", control, "."},
    OpcodeRule{"lpshold", control, "F..*"},
    OpcodeRule{"loopseg", control, "F..*"},
    OpcodeRule{"interp", control, "...."},
    OpcodeRule{"upsamp", control, "."},
    OpcodeRule{"downsamp", control, ".Z"},
    OpcodeRule{"integ", control, ".."},
    OpcodeRule{"diff", control, ".."},
    OpcodeRule{"init", control, ".*"},
    OpcodeRule{"a", control, "."},
    OpcodeRule{"k", control, "."},
    OpcodeRule{"i", control, "."},
    OpcodeRule{"timeinsts", control, ""},
    OpcodeRule{"rms", control, "..."},
    OpcodeRule{"follow", control, ".D"},
    OpcodeRule{"follow2", control, ".TT"},

    OpcodeRule{"tone", filter, "..."},
    OpcodeRule{"atone", filter, "..."},
    OpcodeRule{"tonex", filter, "..N."},
    OpcodeRule{"atonex", filter, "..N."},
    OpcodeRule{"butterlp", filter, "..."},
    OpcodeRule{"butterhp", filter, "..."},
    OpcodeRule{"butterbp", filter, "...."},
    OpcodeRule{"butterbr", filter, "...."},
    OpcodeRule{"butlp", filter, "..."},
    OpcodeRule{"buthp", filter, "..."},
    OpcodeRule{"butbp", filter, "...."},
    OpcodeRule{"butbr", filter, "...."},
    OpcodeRule{"reson", filter, "...ZZ"},
    OpcodeRule{"resonr", filter, "...ZZ"},
    OpcodeRule{"resonz", filter, "...ZZ"},
    OpcodeRule{"resonx", filter, "...NZZ"},
    OpcodeRule{"areson", filter, "...ZZ"},
    OpcodeRule{"moogladder", filter, "...."},
    OpcodeRule{"moogladder2", filter, "...."},
    OpcodeRule{"moogvcf", filter, "....."},
    OpcodeRule{"moogvcf2", filter, "....."},
    OpcodeRule{"lpf18", filter, "....."},
    OpcodeRule{"statevar", filter, ".CAN."},
    OpcodeRule{"svfilter", filter, ".CA.."},
    OpcodeRule{"zdf_ladder", filter, ".CA."},
    OpcodeRule{"zdf_1pole", filter, ".C.."},
    OpcodeRule{"zdf_2pole", filter, ".CA.."},
    OpcodeRule{"zdf_1pole_mode", filter, ".C."},
    OpcodeRule{"zdf_2pole_mode", filter, ".CA."},
    OpcodeRule{"K35_lpf", filter, ".CA..."},
    OpcodeRule{"K35_hpf", filter, ".CA..."},
    OpcodeRule{"diode_ladder", filter, ".CA..."},
    OpcodeRule{"bqrez", filter, "....."},
    OpcodeRule{"rezzy", filter, "....."},
    OpcodeRule{"tbvcf", filter, "......"},
    OpcodeRule{"lowres", filter, "...."},
    OpcodeRule{"lowpass2", filter, "...."},
    OpcodeRule{"vclpf", filter, "...."},
    OpcodeRule{"skf", filter, "....."},
    OpcodeRule{"pareq", filter, "......"},
    OpcodeRule{"rbjeq", filter, "......"},
    OpcodeRule{"eqfil", filter, "....."},
    OpcodeRule{"dcblock", filter, ".."},
    OpcodeRule{"mode", filter, ".CA."},
    OpcodeRule{"streson", filter, ".PU"},

    OpcodeRule{"reverbsc", effect, "..UCZSZ"},
    OpcodeRule{"freeverb", effect, "..UUZZ"},
    OpcodeRule{"nreverb", effect, ".TU"},
    OpcodeRule{"reverb", effect, ".TZ"},
    OpcodeRule{"flanger", effect, ".dSD"},
    OpcodeRule{"phaser1", effect, ".CNSZ"},
    OpcodeRule{"phaser2", effect, ".CTNUAS"},
    OpcodeRule{"distort", effect, ".A.."},
    OpcodeRule{"distort1", effect, ".AAAA."},
    OpcodeRule{"clip", effect, "...."},
    OpcodeRule{"powershape", effect, "..."},
    OpcodeRule{"pdhalf", effect, "...."},
    OpcodeRule{"fold", effect, ".."},
    OpcodeRule{"exciter", effect, "....."},
    OpcodeRule{"hilbert", effect, "."},
    OpcodeRule{"pan2", effect, "..."},
    OpcodeRule{"balance", effect, "...."},
    OpcodeRule{"balance2", effect, "...."},
    OpcodeRule{"gain", effect, "...."},
    OpcodeRule{"dam", effect, "......"},

    OpcodeRule{"delay", delay, ".DZ"},
    OpcodeRule{"delay1", delay, ".Z"},
    OpcodeRule{"delayr", delay, "DZ"},
    OpcodeRule{"delayw", delay, "."},
    OpcodeRule{"deltap", delay, "d"},
    OpcodeRule{"deltapi", delay, "d"},
    OpcodeRule{"deltap3", delay, "d"},
    OpcodeRule{"vdelay", delay, ".MMZ"},
    OpcodeRule{"vdelay3", delay, ".MMZ"},
    OpcodeRule{"comb", delay, ".TDZZ"},
    OpcodeRule{"alpass", delay, ".TDZZ"},
    OpcodeRule{"vcomb", delay, ".TDDZZ"},
    OpcodeRule{"valpass", delay, ".TDDZZ"},

    OpcodeRule{"grain", grain, "AFLAFR..R."},
    OpcodeRule{"grain3",
               grain,
               "FAFARLG....",
               {},
               // Mode 32 starts each window at its first point. Without it a density change can make grain3
               // read after the end of the window.
               "0, 32"},
    OpcodeRule{"syncgrain", grain, "ALARQ..G"},
    OpcodeRule{"fof", grain, "AECBARRRG..TUUZ"},
    OpcodeRule{"fog", grain, "AEXUBARRRG..TUUZ"},

    OpcodeRule{"pluck", physicalModel, "APP..AA"},
    OpcodeRule{"repluck", physicalModel, "UAPUU."},
    OpcodeRule{"wgpluck2", physicalModel, "UAPUU"},
    OpcodeRule{"wgbow", physicalModel, "APAUVA.P"},
    OpcodeRule{"wgbowedbar", physicalModel, "APUAU..UP"},
    OpcodeRule{"wgbrass", physicalModel, "APATVA.P"},
    OpcodeRule{"wgclar", physicalModel, "APSTTUVA.P"},
    OpcodeRule{"wgflute", physicalModel, "APSTTUVA.PSS"},
    OpcodeRule{"marimba", physicalModel, "APUU.VA.T.."},
    OpcodeRule{"vibes", physicalModel, "APUU.VA.T"},
    OpcodeRule{"gogobel", physicalModel, "APUU.VA."},
    OpcodeRule{"shaker", physicalModel, "APHUHT"},
    OpcodeRule{"cabasa", physicalModel, "ATHAA"},
    OpcodeRule{"crunch", physicalModel, "ATHAA"},
    OpcodeRule{"sekere", physicalModel, "ATHAA"},
    OpcodeRule{"sandpaper", physicalModel, "ATHAA"},
    OpcodeRule{"stix", physicalModel, "ATHAA"},
    OpcodeRule{"guiro", physicalModel, "ATHAACC"},
    OpcodeRule{"tambourine", physicalModel, "ATHAACCC"},
    OpcodeRule{"bamboo", physicalModel, "ATHAACCC"},
    OpcodeRule{"dripwater", physicalModel, "ATHAACCC"},
    OpcodeRule{"sleighbells", physicalModel, "ATHAACCC"},

    OpcodeRule{"ftgenonce", table, ".*"},
    OpcodeRule{"table", table, "....."},
    OpcodeRule{"tablei", table, "....."},
    OpcodeRule{"table3", table, "....."},

    OpcodeRule{"abs", math, "."},
    OpcodeRule{"ceil", math, "."},
    OpcodeRule{"floor", math, "."},
    OpcodeRule{"int", math, "."},
    OpcodeRule{"frac", math, "."},
    OpcodeRule{"round", math, "."},
    OpcodeRule{"sqrt", math, "."},
    OpcodeRule{"exp", math, "."},
    OpcodeRule{"log", math, "."},
    OpcodeRule{"log10", math, "."},
    OpcodeRule{"log2", math, "."},
    OpcodeRule{"logbtwo", math, "."},
    OpcodeRule{"powoftwo", math, "."},
    OpcodeRule{"pow", math, "..."},
    OpcodeRule{"sin", math, "."},
    OpcodeRule{"cos", math, "."},
    OpcodeRule{"tan", math, "."},
    OpcodeRule{"sininv", math, "."},
    OpcodeRule{"cosinv", math, "."},
    OpcodeRule{"taninv", math, "."},
    OpcodeRule{"taninv2", math, ".."},
    OpcodeRule{"sinh", math, "."},
    OpcodeRule{"cosh", math, "."},
    OpcodeRule{"tanh", math, "."},
    OpcodeRule{"signum", math, "."},
    OpcodeRule{"divz", math, "..."},
    OpcodeRule{"min", math, ".*"},
    OpcodeRule{"max", math, ".*"},
    OpcodeRule{"sum", math, ".*"},
    OpcodeRule{"product", math, ".*"},
    OpcodeRule{"ampdb", math, "."},
    OpcodeRule{"ampdbfs", math, "."},
    OpcodeRule{"db", math, "."},
    OpcodeRule{"dbamp", math, "."},
    OpcodeRule{"dbfsamp", math, "."},
    OpcodeRule{"cpsmidinn", math, "."},
    OpcodeRule{"octmidinn", math, "."},
    OpcodeRule{"cpsoct", math, "."},
    OpcodeRule{"octcps", math, "."},
    OpcodeRule{"cpspch", math, "."},
    OpcodeRule{"pchoct", math, "."},
    OpcodeRule{"octpch", math, "."},
    OpcodeRule{"cent", math, "."},
    OpcodeRule{"semitone", math, "."},
    OpcodeRule{"octave", math, "."},
    OpcodeRule{"mtof", math, ".."},
    OpcodeRule{"ftom", math, ".."},

    OpcodeRule{"syn_analog", module, "AP.UU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_vcf", module, "AP.UU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_phase", module, "AP.UU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_fold", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_fm", module, "AP.US.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_sixfm", module, "AP.UU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_formant", module, "APP.U.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_additive", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_wave", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_terrain", module, "AP.UU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_chord", module, "APKUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_strings", module, "APKUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_chip", module, "APKVU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_vowel", module, "APUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_swarm", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_noise", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_dust", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_pluck", module, "APUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_bar", module, "APUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_kick", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_snare", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_hat", module, "APUUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_struck", module, "APUUUUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_blown", module, "APUUUUUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_bowed", module, "APUUUUU", {}, {}, CodeSections::voice},
    OpcodeRule{"syn_grains", module, "APgrUU.", {}, {}, CodeSections::voice},
    OpcodeRule{"lpgate", module, ".TU", {}, {}, CodeSections::voice},
    OpcodeRule{"res_modal", resonator, ".PUUUU"},
    OpcodeRule{"res_string", resonator, ".PUUUU"},
    OpcodeRule{"res_strings", resonator, ".PKUUU"},
    OpcodeRule{"res_fm", resonator, ".P.UUS"},
    OpcodeRule{"fx_grains", moduleEffect, "..UU.SUUU.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_stretch", moduleEffect, "..UU.USU.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_looper", moduleEffect, "..UU.USU.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_spectral", moduleEffect, "..US.US.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_space", moduleEffect, "..UUU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_texture", moduleEffect, "..grmU.UU.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_echo", moduleEffect, "..eUU.", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_tape", moduleEffect, "..UUU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_drive", moduleEffect, "..U", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_drift", moduleEffect, "..tUU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_hall", moduleEffect, "..hU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_plate", moduleEffect, "..pU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_fold", moduleEffect, "..UU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_ring", moduleEffect, "..PUU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_vocoder", moduleEffect, "....UUU", {}, {}, CodeSections::fx},
    OpcodeRule{"fx_shift", moduleEffect, "..ffU", {}, {}, CodeSections::fx},
};

std::unordered_set<std::string> readCsoundOpcodes() {
    std::unordered_set<std::string> names;
    CSOUND* csound = csoundCreate(nullptr, ":");
    if (csound == nullptr)
        return names;
    csoundSetMessageCallback(csound, [](CSOUND*, int, const char*, va_list) {});
    opcodeListEntry* entries = nullptr;
    const int count = csoundNewOpcodeList(csound, &entries);
    for (int i = 0; i < count; ++i) {
        const std::string_view full = entries[i].opname != nullptr ? entries[i].opname : "";
        names.emplace(full.substr(0, full.find('.')));
    }
    if (entries != nullptr)
        csoundDisposeOpcodeList(csound, entries);
    csoundDestroy(csound);
    return names;
}

} // namespace

std::span<const OpcodeRule> opcodeRules() {
    return kRules;
}

const OpcodeRule* findOpcodeRule(std::string_view name) {
    static const auto byName = [] {
        std::unordered_map<std::string_view, const OpcodeRule*> map;
        for (const OpcodeRule& rule : kRules)
            map.emplace(rule.name, &rule);
        return map;
    }();
    const auto found = byName.find(name);
    return found == byName.end() ? nullptr : found->second;
}

bool acceptsArgument(const OpcodeRule& rule, int index) {
    return rule.arguments.ends_with('*') || index < static_cast<int>(rule.arguments.size());
}

const ArgumentRange* rangeForArgument(const OpcodeRule& rule, int index) {
    const bool repeats = rule.arguments.ends_with('*');
    const int letters = static_cast<int>(rule.arguments.size()) - (repeats ? 1 : 0);
    if (letters == 0 || (index >= letters && !repeats))
        return nullptr;
    const char code = rule.arguments[static_cast<std::size_t>(std::min(index, letters - 1))];
    const auto* found = std::ranges::find(kRanges, code, &ArgumentRange::code);
    return found == kRanges.end() ? nullptr : &*found;
}

bool isCsoundOpcode(const std::string& name) {
    static const std::unordered_set<std::string> names = readCsoundOpcodes();
    return names.contains(name);
}

} // namespace octet::csound
