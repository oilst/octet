#include "ModuleOrigins.h"
#include "Tokenizer.h"
#include <algorithm>
#include <array>

namespace octet::csound {
namespace {

constexpr std::string_view kMutable = "Mutable Instruments";

// Add a new module here with one line. A test compares this table with the opcode table.
constexpr auto kOrigins = std::to_array<ModuleOrigin>({
    {"syn_chord", "Plaits", kMutable, "plays a complete chord from one note"},
    {"syn_strings", "Plaits", kMutable, "plays a complete chord with the sound of a string machine"},
    {"syn_analog", "Plaits", kMutable, "two analog oscillators with a square and a saw wave"},
    {"syn_vcf", "Plaits", kMutable, "an analog oscillator with its own filter"},
    {"syn_fm", "Plaits", kMutable, "FM synthesis with two sine waves"},
    {"syn_sixfm", "Plaits", kMutable, "FM synthesis with six sine waves, as in digital keyboards"},
    {"syn_phase", "Plaits", kMutable, "phase distortion, which bends a simple wave into a bright one"},
    {"syn_fold", "Plaits", kMutable, "a wavefolder, which folds a simple wave and adds overtones"},
    {"syn_formant", "Plaits", kMutable, "two short grains in each period, which make a tone like a vowel"},
    {"syn_additive", "Plaits", kMutable, "adds many sine waves to one tone, as in an organ"},
    {"syn_wave", "Plaits", kMutable, "a wavetable oscillator, which moves between many stored waves"},
    {"syn_terrain", "Plaits", kMutable, "a path over a landscape of waves, which gives a tone that moves"},
    {"syn_chip", "Plaits", kMutable, "the square waves and fast arpeggios of an old game console"},
    {"syn_vowel", "Plaits", kMutable, "a simple voice that speaks vowels"},
    {"syn_swarm", "Plaits", kMutable, "a swarm of voices with small differences in pitch"},
    {"syn_noise", "Plaits", kMutable, "noise with a filter that follows the note"},
    {"syn_dust", "Plaits", kMutable, "single clicks and particles that ring"},
    {"syn_kick", "Plaits", kMutable, "a kick drum"},
    {"syn_snare", "Plaits", kMutable, "a snare drum"},
    {"syn_hat", "Plaits", kMutable, "a hi-hat"},
    {"syn_pluck", "Plaits", kMutable, "a model of a plucked string"},
    {"syn_bar", "Plaits", kMutable, "a model of a bar or a bell that a mallet hits"},
    {"syn_struck", "Elements", kMutable, "a model of an object that a mallet hits"},
    {"syn_blown", "Elements", kMutable, "a model of an object or a tube that air blows"},
    {"syn_bowed", "Elements", kMutable, "a model of an object that a bow plays"},
    {"lpgate", "Plaits", kMutable, "a low-pass gate, which makes a sound soft and dark while it fades"},
    {"res_modal", "Rings", kMutable, "a resonator that rings as a bar, a bell or a glass"},
    {"res_string", "Rings", kMutable, "a resonator that rings as one string"},
    {"res_strings", "Rings", kMutable, "a resonator with several strings, which ring as a chord"},
    {"res_fm", "Rings", kMutable, "an FM voice that follows the level of its input"},
    {"fx_grains", "Clouds", kMutable, "cuts the sound into many short grains and makes a cloud of them"},
    {"fx_stretch", "Clouds", kMutable, "stretches the sound in time and changes its pitch"},
    {"fx_looper", "Clouds", kMutable, "a delay that can repeat a loop"},
    {"fx_spectral", "Clouds", kMutable, "blurs and freezes the frequencies of the sound"},
    {"fx_space", "Rings", kMutable, "a reverb"},
});

} // namespace

std::span<const ModuleOrigin> moduleOrigins() {
    return kOrigins;
}

void findModules(std::string_view code, std::vector<SoundModule>& modules) {
    for (const Token& token : tokenize(code)) {
        if (token.kind != TokenKind::identifier)
            continue;
        const auto origin = std::ranges::find(kOrigins, token.text, &ModuleOrigin::opcode);
        const bool isKnown = std::ranges::find(modules, token.text, &SoundModule::word) != modules.end();
        if (origin == kOrigins.end() || isKnown)
            continue;
        modules.push_back({token.text, std::string(origin->original), std::string(origin->author),
                           std::string(origin->role)});
    }
}

} // namespace octet::csound
