#include "ReferenceText.h"
#include "OpcodeTable.h"
#include <locale>
#include <optional>
#include <sstream>

namespace octet::csound {
namespace {

constexpr const char* kIntroduction =
    R"(The sound engine is Csound 7. A track has two pieces of code: "voice" and "fx".

VOICE: the body of a Csound instrument that plays one note. Do not write "instr" or "endin". These variables already exist:
  iNote (MIDI number), iFreq (Hz), iVel (0 to 1), iDur (seconds, the same as p3), iBeat and kBeat (seconds per beat),
  kK1 kK2 kK3 kK4 (the four knobs, live, already in the ranges that you define), iK1 iK2 iK3 iK4 (the same at the start of the note).
Your code must assign the audio variables aL and aR. Keep the peak of one note around 0.3.
The note is released after iDur: use an envelope with a release segment (linsegr, expsegr, madsr), or set p3 yourself for percussive sounds (for example p3 = 0.4). A note can last 60 seconds at most.

FX: the body of a second instrument that runs all the time. aL and aR already hold the sum of the notes of the track. Change them in place (delay, reverb, drive, tremolo, filter sweeps). The knob variables, iBeat and kBeat also exist here. The note variables and p3 do not. Tempo-synced times come from kBeat. Leave "fx" empty if the track needs no effect.

RULES FOR THE CODE. The engine rejects code that breaks a rule and names the line:
- Csound 7, classic syntax, one statement on each line. Use only the opcodes in the list below, with their exact argument order. All other opcodes are blocked.
- There are no audio files and no samples. The instrument must synthesise everything.
- No text strings, no "$" macros, no "#" commands, no arrays.
- No global variables, no score statements, no opcode definitions, no out, outs or outch.
- No loops, jumps, labels or reinit. Use if / elseif / else / endif, or (condition ? a : b).
- Variable names start with i, k or a. Assign each variable before you read it, in the same body.
- Make a table with ftgenonce 0, 0, size, GEN number, arguments. All of them must be plain numbers from -100000 to 100000. The size is a power of two from 16 to 65536. Use GEN 2, 5, 7, 9, 10, 11, 13, 14, 16, 19, 20 or 21.
- The time of delayr must be a plain number: at most 10 seconds in "fx" and 2 seconds in "voice". End each delay line with delayw before you start the next one.
- The engine keeps risky arguments in a safe range, for example oscillator frequencies up to 20000 Hz.
- All constant delay times together can be at most 30 seconds in "fx" and 4 seconds in "voice".
- One statement can have at most 200 operators and functions. Write a long formula as some short statements.
- The track can use at most 25 percent of one processor core. Prefer one good oscillator and filter to many.
- Feedback amounts must stay below 1 and filter cutoffs between 20 and 18000 (use limit). The resonance of moogladder is from 0 to 0.95.
- At most 64 notes sound at the same time. Keep releases short and use few oscillators for each note.
)";

constexpr const char* kSoundRules = R"(
DRUMS AND PERCUSSION (when "pitched" is false):
- The notes are General MIDI drum numbers (36 kick, 37 rim, 38 snare, 39 clap, 42 closed hat, 46 open hat, 49 crash, 54 tambourine, 62 to 64 congas, 70 maracas, 82 shaker). Let the voice choose its sound from iNote with if / elseif.
- Build every drum from tuned, decaying resonances, not from raw noise. Kicks, toms, congas and hand drums are a sine oscillator or "mode" resonators with a fast downward pitch bend and an exponential decay.
- Noise is only a strike: under 10 ms and low-passed for skins and wood, or short and band-passed for hats, shakers and claps. Never sustained, never unfiltered, never as a constant bed.
- For "organic", "tribal", "wooden", "skin" or "hand" drums use two or three mode resonators at inharmonic ratios (1, 1.59, 2.14) excited by a short filtered noise burst. Lower notes are bigger drums. You may use any note numbers as drum sizes. Let iVel change both level and brightness.
- Write a real groove: accents, ghost notes at low velocity, and space. Do not fill every sixteenth at full level.
- Keep reverb and drive subtle unless the request asks for them. If the request mentions decay, make one knob the decay time.

CLEAN SOUND: unless the request asks for noise or distortion, the result must not sound noisy or harsh: no broadband noise layers, moderate resonance, no drive by default, and effects mixed low.

GRANULAR TEXTURES: granulate a wavetable that you make with ftgenonce (grain, grain3, fog, syncgrain), or strike resonators with random impulses (dust into mode). There are no samples to granulate.

BLOWN, BOWED AND PLUCKED INSTRUMENTS: use wgflute, wgclar, wgbrass, wgbow, pluck or wgpluck2. Put dcblock after a blown or bowed model, and add a soft low-pass and one or two band-pass filters for the body.

KNOBS: exactly four, in the order kK1 to kK4. Choose the four things that a musician would most want to turn for THIS sound. USE every knob in the code. The engine renders the track with each knob at its minimum and at its maximum. It rejects a knob without an audible difference.
)";

std::string familyTitle(OpcodeFamily family) {
    switch (family) {
    case OpcodeFamily::oscillator:
        return "Oscillators";
    case OpcodeFamily::noise:
        return "Noise and random values";
    case OpcodeFamily::envelope:
        return "Envelopes";
    case OpcodeFamily::control:
        return "Control signals";
    case OpcodeFamily::filter:
        return "Filters and resonators";
    case OpcodeFamily::effect:
        return "Effects, stereo and dynamics";
    case OpcodeFamily::delay:
        return "Delays";
    case OpcodeFamily::grain:
        return "Grains";
    case OpcodeFamily::physicalModel:
        return "Physical models";
    case OpcodeFamily::table:
        return "Tables";
    case OpcodeFamily::math:
        return "Mathematics and conversion";
    }
    return {};
}

void writeOpcodeList(std::ostringstream& text) {
    text << "\nOPCODES. These are all permitted opcodes. The arguments follow in parentheses where they are "
            "easy to "
            "confuse:\n";
    std::optional<OpcodeFamily> family;
    for (const OpcodeRule& rule : opcodeRules()) {
        if (family != rule.family) {
            text << (family ? "\n- " : "- ") << familyTitle(rule.family) << ": ";
            family = rule.family;
        } else {
            text << ", ";
        }
        text << rule.name;
        if (!rule.usage.empty())
            text << " (" << rule.usage << ")";
    }
    text << "\n";
}

void writeRecipe(std::ostringstream& text, const Recipe& recipe) {
    text << "\n" << recipe.description << "\nKnobs: ";
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Knob& knob = recipe.part.knobs[i];
        text << (i > 0 ? "; " : "") << "kK" << i + 1 << " " << knob.label << " " << knob.min << " to "
             << knob.max << (knob.unit.empty() ? "" : " ") << knob.unit << ", starts at " << knob.value;
    }
    text << "\nvoice:\n" << codeSection(recipe.part.code, "voice");
    text << "\nfx:\n" << codeSection(recipe.part.code, "fx") << "\n";
}

} // namespace

std::string makeReferenceText() {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << kIntroduction;
    writeOpcodeList(text);
    text << kSoundRules << "\nTESTED EXAMPLES:\n";
    for (const Recipe& recipe : referenceRecipes())
        writeRecipe(text, recipe);
    return text.str();
}

} // namespace octet::csound
