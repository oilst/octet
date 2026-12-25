#include "ReferenceText.h"
#include "OpcodeGuide.h"
#include <locale>
#include <optional>
#include <sstream>

namespace octet::csound {
namespace {

constexpr const char* kIntroduction =
    R"text(The sound engine is Csound 7. A track has two pieces of code: "voice" and "fx".

VOICE: the body of a Csound instrument that plays one note. Do not write "instr" or "endin". These variables already exist:
  iNote (MIDI number), iFreq (Hz), iVel (0 to 1), iDur (the written length in seconds), iBeat and kBeat (seconds per beat),
  kK1 kK2 kK3 kK4 (the four knobs, live and smooth, already in the ranges that you define), iK1 iK2 iK3 iK4 (the same at the start of the note), sr (the sample rate).
Your code must assign the audio variables aL and aR. Keep the peak of one note around 0.3. The engine measures the first two bars with notes and then sets the volume of the track, so do not make later bars much louder.
The note plays for p3 seconds and then for the release of linsegr, expsegr or madsr. At first p3 is iDur. For percussive sounds set p3 yourself, before the envelopes: p3 = 0.4, or p3 = 0.1 + iK2. The written length then has no effect. If there is no release, the envelope must be 0 at p3, or the note ends with a click. A note can last 60 seconds at most.

FX: the body of a second instrument that runs all the time. aL and aR already hold the sum of the notes of the track. Change them in place (delay, reverb, drive, tremolo, filter sweeps). Use only kK1 to kK4 and kBeat here: iK1 to iK4 and iBeat never change in fx, so the knob would do nothing. The note variables and p3 do not exist. An envelope runs only once, when the playback starts. For repeated movement use lfo, or phasor and loopseg with the rate 1 / kBeat. Leave "fx" empty if the track needs no effect.

RATES. Most errors come from this. The first letter of a name sets its rate: i is one value at the start of the note, k is a control value that changes all the time, a is audio.
- An i variable, p3, and each argument that starts with i accept no k value. The times and levels of envelopes are such arguments. Use iK1 to iK4 there, not kK1 to kK4. Correct: p3 = 0.1 + iK2. Wrong: p3 = 0.1 + kK2.
- An argument that starts with k accepts i and k values, but no audio. An argument that starts with a accepts only audio: write a(k1). An argument that starts with x accepts all.
- All oscillators except lfo, and phasor, rand, randh, randi, randomi and randomh give audio inside the arguments of an opcode. Where a k value is necessary, write oscili:k(0.01, 5), or assign it to a k variable first.
- Inside a longer expression, envelopes, lfo and dust change only each 32 samples. For a smooth sound assign them to an a variable first: aenv linsegr 0, 0.005, 1, 0.1, 0.
- A condition compares i and k values, not audio. The two results of (condition ? x : y) must both be audio or both not: (kx > 0 ? a1 : a(0)).
- An if with a k value in its condition runs the i statements of ALL its branches, and the last one wins. So choose p3, i variables and envelopes only with iNote, iVel, iDur or iK1 to iK4.
- Before an if block that makes audio, write asig = 0. If not, the note is silent or repeats its last samples.
- To keep a value from one control period to the next (feedback, hold), start with kx init 0. The statement kx = 0 sets it to 0 again each time.

RULES FOR THE CODE. The engine rejects code that breaks a rule and names the line:
- Csound 7, one statement on each line. Both forms are correct: "asig butterlp asig, 900" and "asig = butterlp(asig, 900)". Also correct: +=, *=, &&, ||, ^ and comments with ";". Not correct: "else if" (write elseif), a statement after "then" on the same line, "and", "or", "**", a type after a name.
- Use only the opcodes in the list below, with their exact argument order.
- There are no audio files and no samples. The instrument must synthesise everything.
- No text strings, no "$" macros, no "#" commands, no arrays.
- No global variables, no score statements, no opcode definitions, no out, outs or outch.
- No loops, jumps, labels or reinit. Use if / elseif / else / endif, or (condition ? a : b).
- Variable names start with i, k or a. Do not use kr, ksmps or the name of an opcode, for example atone, adsr or int. Assign each variable before you read it, in the same body.
- The first time of an envelope must be above 0 (except in madsr and mxadsr), or the note is silent or fails. If a knob sets the attack, write iK1 + 0.002.
- The time of delayr must be a plain number: at most 10 seconds in "fx" and 2 seconds in "voice". It must be longer than your longest tap at a slow tempo: at 60 beats per minute, kBeat is 1. End each delay line with delayw before you start the next one.
- All constant delay times together can be at most 30 seconds in "fx" and 4 seconds in "voice".
- Many arguments have limits. The engine rejects a plain number outside a limit. It moves a variable, a knob or an expression to the nearest limit without a message, and the sound is then wrong. The limits are: 20000 Hz for oscillators and filters, 20 to 12000 Hz for the pitch of physical models, 100 Hz for vibrato, jspline, rspline and jitter, -1000 to 1000 for amplitudes and for the minimum and maximum of random opcodes, 0.001 to 60 seconds for the times of portk, follow2, nreverb and comb, 2000 grains or clicks per second, and 2 seconds for one grain.
- For a random cutoff, multiply a small random value: iR = 300 + 4000 * rnd(1), or kr1 rspline 0.3, 1, 0.2, 1 and then kr1 * 4000. Do not write iR random 300, 4300.
- One statement can have at most 200 operators and functions. The voice can have 8000 characters and fx 6000.
- The track can use at most 25 percent of one processor core. Prefer one good oscillator and filter to many.
- Feedback amounts must stay below 1 and filter cutoffs between 20 and 18000 (use limit).
- At most 64 notes sound at the same time. Keep releases short and use few oscillators for each note.

TABLES: itab ftgenonce 0, 0, size, GEN number, arguments. All of them must be plain numbers from -100000 to 100000. The size is a power of two from 16 to 65536. There is no table 1 at the start. Useful lines:
  0, 0, 8192, 10, 1, 0.5, 0.3 (a wave: the levels of the harmonics)
  0, 0, 8192, 9, 1, 1, 0, 3.5, 0.5, 0 (partial, level, phase, and so on)
  0, 0, 8192, 7, 0, 4096, 1, 4096, 0 (lines: value, points, value. The points together must be the size)
  0, 0, 8192, 5, 1, 8192, 0.001 (the same with exponential curves, no value 0)
  0, 0, 8192, 20, 2, 1 (a window for grains)
  0, 0, 16, -2, 0, 3, 7, 12 (a list of values. The minus sign keeps the values. Without it the largest value becomes 1)
GEN 11, 13, 14, 16, 19 and 21 are also permitted.
)text";

constexpr const char* kSoundRules = R"text(
DRIVE: write aL = tanh(aL * kdrive) * 0.5, with kdrive from 1 to 10.

WET SIGNALS: reverbs, delays, phasers and flanger give only the wet signal. Add it to the dry signal.

DRUMS AND PERCUSSION:
- The notes are General MIDI drum numbers (36 kick, 37 rim, 38 snare, 39 clap, 41 43 45 47 48 50 toms, 42 closed hat, 46 open hat, 49 crash, 51 ride, 54 tambourine, 56 cowbell, 60 61 bongos, 62 to 64 congas, 70 maracas, 75 claves, 76 77 wood blocks, 82 shaker). Let the voice choose its sound from iNote with if / elseif, and always end with an else.
- Build every drum from tuned, decaying resonances, not from raw noise. Kicks, toms, congas and hand drums are a sine oscillator or "mode" resonators with a fast downward pitch bend and an exponential decay.
- Noise is only a strike: under 10 ms and low-passed for skins and wood, or short and band-passed for snares, hats, shakers and claps. In a drum sound it is never sustained and never unfiltered.
- For "organic", "tribal", "wooden", "skin" or "hand" drums use two or three mode resonators at inharmonic ratios (1, 1.59, 2.14) excited by a short filtered noise burst. Lower notes are bigger drums. You may use any note numbers as drum sizes. Let iVel change both level and brightness.
- One note cannot stop a different note. To choke an open hat, let its written length end where the closed hat starts, do not set p3 for it, and use a release of 0.01.
- Write a real groove: accents, ghost notes at low velocity, and space. Do not fill every sixteenth at full level.
- Keep reverb and drive subtle unless the request asks for them. If the request mentions decay, make one knob the decay time.

SLIDES: a voice does not know the note before it. A slide or a bend is a pitch line inside one note: kbend linseg -5, 0.1, 0 and then iFreq * semitone(kbend). Choose the notes that slide with iVel or iDur. If all notes must glide into each other, as in an acid bass, make the synth in "fx": see the example "Mono synth with glide".

CLEAN SOUND: unless the request asks for noise or distortion, the result must not sound noisy or harsh: no broadband noise layers, moderate resonance, no drive by default, and effects mixed low.

NOISE TEXTURES: if the request is for a natural or mechanical sound that is noise, such as weather, water, breath, steam or tape, then noise is the sound, and the rules above for noise do not apply. Use a different noise for each channel, filter it, and move its level and cutoff slowly with jspline. Make drops and crackle with dust2 into butterbp or mode. Use one or two long notes with a slow attack and a slow release.

LOOP: the track repeats without a gap. Releases, reverb and delay continue over the loop end. Do not write a note that is longer than the loop.

GRANULAR TEXTURES: granulate a wavetable that you make with ftgenonce (grain, grain3, fog, syncgrain), or strike resonators with random impulses (dust into mode). There are no samples to granulate.

BLOWN, BOWED AND PLUCKED INSTRUMENTS: use wgflute, wgclar, wgbow, pluck or wgpluck2. Put dcblock after them, and add a soft low-pass and one or two band-pass filters for the body. For brass use vco2 with a low-pass filter that opens with the envelope. For pluck and wgpluck2 set p3 to the ring time. wgflute, wgclar, marimba, vibes and the shaker models stop at the written end of the note: p3 and linsegr do not make them longer. wgbow follows p3, but not linsegr. Write notes of at least 0.3 s for wgflute, wgclar and wgbow, because shorter notes are almost silent, and let the reverb ring. A knob for breath needs its own filtered noise, because the breath of the models is hardly audible.

KNOBS: exactly four, in the order kK1 to kK4. Choose the four things that a musician would most want to turn for THIS sound. USE every knob in the code, as kK or as iK. The unit is Hz, s, %, x or empty. A knob with the unit % has values from 0 to 1, and the screen shows 0 to 100: so do not divide it by 100. Knobs in Hz and s need a minimum above 0.
The engine renders the first two bars with notes, and turns one knob at a time from its minimum to its maximum. The other knobs keep their starting values. It rejects a knob without a clear difference, for example a vibrato that starts later than the notes end, the rate of an effect whose depth starts at 0, or a sound that comes only in bar 3. Give each knob a wide range. A knob for a quiet or rare layer (room, clicks, rattle) fails most often: make its maximum loud.
)text";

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

/// Functions of one value come together on one line, because their names tell everything.
bool needsNoExplanation(const OpcodeUsage& usage) {
    return usage.family == OpcodeFamily::math && usage.note.empty() && usage.outputs.empty();
}

void writeOpcodeList(std::ostringstream& text) {
    text << "\nOPCODES. The arguments are in parentheses: the first letter is the rate, brackets contain "
            "optional "
            "arguments, and you must write the numbers as they are. The word after -> is the output. Without "
            "it, the opcode gives one audio signal. Always write all outputs. An i output needs i values in "
            "all arguments.\n";
    std::optional<OpcodeFamily> family;
    std::string simple;
    for (const OpcodeUsage& usage : opcodeUsages()) {
        if (needsNoExplanation(usage)) {
            simple += (simple.empty() ? "" : ", ") + std::string(usage.name);
            continue;
        }
        if (family != usage.family) {
            text << familyTitle(usage.family) << ":\n";
            family = usage.family;
        }
        text << "- " << usage.name << " (" << usage.arguments << ")";
        if (!usage.outputs.empty())
            text << " -> " << usage.outputs;
        if (!usage.note.empty())
            text << ": " << usage.note;
        text << "\n";
    }
    text << "- Functions of one value, with the rate of the value: " << simple << "\n";
}

void writeRecipe(std::ostringstream& text, const Recipe& recipe) {
    text << "\n" << recipe.description << "\nKnobs: ";
    for (std::size_t i = 0; i < kKnobCount; ++i) {
        const Knob& knob = recipe.part.knobs[i];
        text << (i > 0 ? "; " : "") << "kK" << i + 1 << " " << knob.label << " " << knob.min << " to "
             << knob.max << (knob.unit.empty() ? "" : " (unit " + knob.unit + ")") << ", starts at "
             << knob.value;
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
