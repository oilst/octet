#include "ReferenceText.h"
#include "OpcodeGuide.h"
#include <array>
#include <locale>
#include <optional>
#include <sstream>

namespace octet::csound {
namespace {

constexpr const char* kIntroduction =
    R"text(The sound engine is Csound 7. A track has two pieces of code: "voice" and "fx".

VOICE: the body of a Csound instrument that plays one note. Do not write "instr" or "endin". These variables already exist:
  iNote (MIDI number), iFreq (Hz), iVel (0 to 1), iDur (the written length in seconds), iBeat and kBeat (seconds per beat),
  kK1 to kK16 (the sixteen knobs, live and smooth, already in the ranges that you define), iK1 to iK16 (the same at the start of the note), sr (the sample rate).
Your code must assign the audio variables aL and aR. Keep the peak of one note around 0.3. The engine measures the first two bars with notes and then sets the volume of the track, so do not make later bars much louder.
The note plays for p3 seconds and then for the release of linsegr, expsegr or madsr. At first p3 is iDur. For percussive sounds set p3 yourself, before the envelopes: p3 = 0.4, or p3 = 0.1 + iK6. The written length then has no effect. If there is no release, the envelope must be 0 at p3, or the note ends with a click. A note can last 60 seconds at most.

FX: the body of a second instrument that runs all the time. aL and aR already hold the sum of the notes of the track. Change them in place (delay, reverb, drive, tremolo, filter sweeps). Use only kK1 to kK16 and kBeat here: iK1 to iK16 and iBeat never change in fx, so the knob would do nothing. The note variables and p3 do not exist. An envelope runs only once, when the playback starts. For repeated movement use lfo, or phasor and loopseg with the rate 1 / kBeat. The page EFFECTS always needs code in "fx". Write drive, echo and room there, and not in the voice: in the voice, each note needs its own processor time.

RATES. Most errors come from this. The first letter of a name sets its rate: i is one value at the start of the note, k is a control value that changes all the time, a is audio.
- An i variable, p3, and each argument that starts with i accept no k value. The times and levels of envelopes are such arguments. Use iK1 to iK16 there, not kK1 to kK16. Correct: p3 = 0.1 + iK6. Wrong: p3 = 0.1 + kK6.
- An argument that starts with k accepts i and k values, but no audio. An argument that starts with a accepts only audio: write a(k1). An argument that starts with x accepts all.
- All oscillators except lfo, and phasor, rand, randh, randi, randomi and randomh give audio inside the arguments of an opcode. Where a k value is necessary, write oscili:k(0.01, 5), or assign it to a k variable first.
- Inside a longer expression, envelopes, lfo and dust change only each 32 samples. For a smooth sound assign them to an a variable first: aenv linsegr 0, 0.005, 1, 0.1, 0.
- A condition compares i and k values, not audio. The two results of (condition ? x : y) must both be audio or both not: (kx > 0 ? a1 : a(0)).
- An if with a k value in its condition runs the i statements of ALL its branches, and the last one wins. So choose p3, i variables and envelopes only with iNote, iVel, iDur or iK1 to iK16.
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
- The first time of an envelope must be above 0 (except in madsr and mxadsr), or the note is silent or fails. If a knob sets the attack, write iK5 + 0.002.
- The time of delayr must be a plain number: at most 10 seconds in "fx" and 2 seconds in "voice". It must be longer than your longest tap at a slow tempo: at 60 beats per minute, kBeat is 1. End each delay line with delayw before you start the next one.
- All constant delay times together can be at most 30 seconds in "fx" and 4 seconds in "voice".
- Many arguments have limits. The engine rejects a plain number outside a limit. It moves a variable, a knob or an expression to the nearest limit without a message, and the sound is then wrong. The limits are: 20000 Hz for oscillators and filters, 20 to 12000 Hz for the pitch of physical models, 100 Hz for vibrato, jspline, rspline and jitter, -1000 to 1000 for amplitudes and for the minimum and maximum of random opcodes, 0.001 to 60 seconds for the times of portk, follow2, nreverb and comb, 2000 grains or clicks per second, and 2 seconds for one grain.
- For a random cutoff, multiply a small random value: iR = 300 + 4000 * rnd(1), or kr1 rspline 0.3, 1, 0.2, 1 and then kr1 * 4000. Do not write iR random 300, 4300.
- One statement can have at most 200 operators and functions. The voice can have 8000 characters and fx 6000.
- The track can use at most 25 percent of one processor core. Prefer one good oscillator and filter to many.
- Feedback amounts must stay below 1 and filter cutoffs between 20 Hz and itop: itop = (sr < 45000 ? sr * 0.35 : 16000) and then kcut limit kK13 * 4, 20, itop.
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

/// How to select a sound module (F8, F9).
constexpr const char* kSoundSource = R"text(
SOUND SOURCE. Choose the source first. The modules (syn_, res_, fx_ and lpgate) are complete instruments and effects with a rich, natural sound. Use one if the request matches a line below. Use the other opcodes if they fit better.
- Dub, house or techno chord, stab: syn_chord with a short filter envelope, then fx_echo and fx_hall
- String machine, 70s or dusty pad: syn_strings. Drone, wall of sound: syn_swarm, syn_terrain or syn_wave
- Mallet, marimba, bell, gong, glass, metal or wood that somebody strikes: syn_struck, or syn_bar for many short notes
- Bowed metal, bowed glass, dark strings: syn_bowed. Singing bowl: syn_bowed for the rubbed bowl, syn_struck for a strike. Breath, flute, reed, pipe, duct: syn_blown
- Guitar, harp, lute, zither, any plucked string: syn_pluck. Strings that ring with a sound: res_strings
- Electric piano, organ, brass, choir, bell or bass from FM: syn_sixfm. Your own FM sound: syn_fm
- Soft or felt piano: syn_sixfm patch 1 with a low kbright, or patch 0. There is no real grand piano
- Kick, snare, hat of a drum machine: syn_kick, syn_snare, syn_hat
- Big or tribal drum: syn_struck with kgeometry 0.5 to 0.65, a low kfreq and a short decay, or a noise burst into res_modal. Bongo, soft pluck: any tone into lpgate
- Analog bass or lead: syn_vcf or syn_analog. Digital or metallic tone: syn_phase, syn_fold, syn_formant
- Voice, robot, vowel: syn_vowel. 8-bit game: syn_chip. Pure, glassy partials: syn_additive
- Rain, sparks, vinyl crackle: syn_dust. Wind, riser: syn_noise
- Airy pad, glass choir, moving cloud: syn_grains. Scattered, broken or shimmering texture from a sound: fx_texture. Smear: fx_spectral
- Echo: fx_echo. Dub: fx_echo with itape 1, then fx_hall
- Room: fx_hall for drums and stabs, fx_plate for chords and melodies, fx_drift for ambient, fx_space for a light room
- Dusty, lo-fi, old, warm: fx_tape at the end of fx. Techno grit, punch: fx_drive
- Slow, wide movement: fx_shift. Talking or pulsing chord: fx_vocoder. Bright, moving overtones: fx_fold. Metal, robot: fx_ring
- A pure sine or sub bass, a simple saw, an acid line with glide, noise that you filter yourself: the other opcodes
RULES FOR THE MODULES:
- One or two sources are enough. Do not use a module only because it exists. One note of a module needs 0.1 to 0.3 percent of a processor core, a dense syn_grains 0.8, and an effect 0.1 to 2 percent.
- kamp is the peak level, and kfreq is in Hz. The other arguments go from 0 to 1 if the list gives no other range. All k arguments, also kfreq, can move while the note sounds.
- syn_kick, syn_snare, syn_hat, syn_pluck, syn_bar, syn_struck and syn_sixfm start with the note and decay. Set p3 to the ring time for single hits. In a melody keep p3 and use linsegr with a release of 0.1 to 0.3, or the notes ring together. All other modules sound all the time: multiply them by your envelope.
- A sound that never changes is dull. Move one or two arguments slowly with lfo or jspline, or with an envelope in each note, and let iVel change the brightness.
- A module that plays a chord needs one note for each chord: do not write the chord as notes also. Select a chord that has only notes of the scale. In A minor, m9 fits on A and D, but not on E. You can choose the chord for each note: ich = (iNote % 12 == 9 ? 5 : 4). ichord 0 gives single notes and octaves. If no chord fits, use a different source and write the notes one by one.
- fx_drive, fx_tape, fx_fold, fx_ring and fx_vocoder replace the sound. All other effect modules and the resonators give only the wet signal: add the dry signal. Their level is about the level of the input.
- Order in fx: fx_fold or fx_drive, then fx_shift or fx_texture, then fx_echo, then one reverb, then fx_tape. Use two or three of them, not all. One reverb is enough: with a high kreverb you need no other.
- kfreeze is a knob or a slow change from 0 to 1. A constant 1 holds the first second that the effect hears (fx_texture: 4 seconds), and nothing later.
)text";

/// Some paragraphs are different with the sound modules, because the modules are the better tool there.
struct RuleParagraph {
    std::string_view text;
    std::string_view withoutModules; // empty if the text is the same
};

constexpr std::array kSoundRules = {
    RuleParagraph{R"text(
DRIVE: write kdrive = 1 + 9 * kK9 and then aL = tanh(aL * kdrive) / (1 + 2 * kK9). At 0 this is almost the dry sound, and the division limits the level.)text",
                  {}},
    RuleParagraph{" For drums and bass fx_drive is better, and for a whole track fx_tape.\n", "\n"},
    RuleParagraph{R"text(
WET SIGNALS: reverbs, delays, phasers and flanger give only the wet signal. Add it to the dry signal.

TWO BANDS: butterlp and butterhp with the same cutoff cancel each other there when you add them. Subtract one of them, or give the sub its own sine.

DRUMS AND PERCUSSION:
- The notes are General MIDI drum numbers (36 kick, 37 rim, 38 snare, 39 clap, 41 43 45 47 48 50 toms, 42 closed hat, 46 open hat, 49 crash, 51 ride, 54 tambourine, 56 cowbell, 60 61 bongos, 62 to 64 congas, 70 maracas, 75 claves, 76 77 wood blocks, 82 shaker). Let the voice choose its sound from iNote with if / elseif, and always end with an else.
)text", {}},
    RuleParagraph{R"text(- For a drum machine use syn_kick, syn_snare and syn_hat. For real skins, wood and metal use syn_struck, syn_bar or res_modal. Lower notes are bigger drums. You may use any note numbers as drum sizes. Let iVel change both level and brightness.
- If you build a drum yourself, use tuned, decaying resonances and not raw noise: a sine with a fast downward pitch bend, or two or three "mode" resonators at inharmonic ratios (1, 1.59, 2.14) with mpulse 1, 60 as their input. A noise burst as the only input gives each hit a random level. Noise is only a quiet strike under 10 ms, or short and band-passed for snares, hats, shakers and claps.
- Balance: a kick has much more energy than its peak shows. Hats, shakers, clicks and small drums need the same kamp as the kick or more, or nobody hears them.
)text",
                  R"text(- Build every drum from tuned, decaying resonances, not from raw noise. Kicks, toms, congas and hand drums are a sine oscillator or "mode" resonators with a fast downward pitch bend and an exponential decay.
- Noise is only a strike: under 10 ms and low-passed for skins and wood, or short and band-passed for snares, hats, shakers and claps. In a drum sound it is never sustained and never unfiltered.
- For "organic", "tribal", "wooden", "skin" or "hand" drums use two or three mode resonators at inharmonic ratios (1, 1.59, 2.14) excited by mpulse 1, 60, with a quiet, short noise burst for the strike. The burst alone gives each hit a random level. Lower notes are bigger drums. You may use any note numbers as drum sizes. Let iVel change both level and brightness.
)text"},
    RuleParagraph{R"text(- One note cannot stop a different note. To choke an open hat, let its written length end where the closed hat starts, do not set p3 for it, and use a release of 0.01.
- Write a real groove: accents, ghost notes at low velocity, and space. Do not fill every sixteenth at full level.
- Keep reverb and drive subtle unless the request asks for them. Words such as huge, epic, cinematic or cathedral ask for a loud reverb, about half the level of the dry sound.

SLIDES: a voice does not know the note before it. A slide or a bend is a pitch line inside one note: kbend linseg -5, 0.1, 0 and then iFreq * semitone(kbend). Choose the notes that slide with iVel or iDur. If all notes must glide into each other, as in an acid bass, make the synth in "fx": see the example "Mono synth with glide".

CLEAN SOUND: unless the request asks for noise or distortion, the result must not sound noisy or harsh: no broadband noise layers, moderate resonance, little drive (0.25 at most), and effects mixed low. This rule is for the starting values of the knobs. The maximum of an effect must be easy to hear.

)text", {}},
    RuleParagraph{R"text(NOISE TEXTURES: if the request is for a natural or mechanical sound that is noise, such as weather, water, breath, steam or tape, then noise is the sound, and the rules above for noise do not apply. Use a different noise for each channel, filter it, and move its level and cutoff slowly with jspline. Make drops, sparks and crackle with syn_dust, and wind with syn_noise. Vinyl crackle: single clicks over silence sound like a fault. Always put soft, constant surface noise under them, give the clicks different levels, and send a little of them into the reverb. Use one or two long notes with a slow attack and a slow release.
)text",
                  R"text(NOISE TEXTURES: if the request is for a natural or mechanical sound that is noise, such as weather, water, breath, steam or tape, then noise is the sound, and the rules above for noise do not apply. Use a different noise for each channel, filter it, and move its level and cutoff slowly with jspline. Make drops and crackle with dust2 into butterbp or mode. Use one or two long notes with a slow attack and a slow release.
)text"},
    RuleParagraph{R"text(
LOOP: the track repeats without a gap. Releases, reverb and delay continue over the loop end. Do not write a note that is longer than the loop.

)text", {}},
    RuleParagraph{R"text(GRANULAR TEXTURES: use syn_grains, or write a sound in voice and send it into fx_texture, fx_stretch or fx_spectral. There are no samples to granulate.
)text",
                  R"text(GRANULAR TEXTURES: granulate a wavetable that you make with ftgenonce (grain, grain3, fog, syncgrain), or strike resonators with random impulses (dust into mode). There are no samples to granulate.
)text"},
    RuleParagraph{R"text(
)text", {}},
    RuleParagraph{R"text(BLOWN, BOWED AND PLUCKED INSTRUMENTS: use syn_blown, syn_bowed and syn_pluck, and not the older models wgflute, wgclar, wgbow, pluck and wgpluck2. The example "Plucked" has two of them only to show its knobs. kair and kbow are good knobs. For brass use patch 16 of syn_sixfm, or vco2 with a low-pass filter that opens with the envelope.
)text",
                  R"text(BLOWN, BOWED AND PLUCKED INSTRUMENTS: use wgflute, wgclar, wgbow, pluck or wgpluck2. Put dcblock after them, and add a soft low-pass and one or two band-pass filters for the body. For brass use vco2 with a low-pass filter that opens with the envelope. For pluck and wgpluck2 set p3 to the ring time. wgflute, wgclar, marimba, vibes and the shaker models stop at the written end of the note: p3 and linsegr do not make them longer. wgbow follows p3, but not linsegr. Write notes of at least 0.3 s for wgflute, wgclar and wgbow, because shorter notes are almost silent, and let the reverb ring. A knob for breath needs its own filtered noise, because the breath of the models is hardly audible.
)text"},
};

constexpr const char* kKnobRules = R"text(
KNOBS: exactly sixteen, on four pages of four. TEXTURE is kK1 to kK4, SHAPE is kK5 to kK8, EFFECTS is kK9 to kK12, FILTER is kK13 to kK16. iK1 to iK16 are the same at the start of the note. Select the four knobs of each page that are most useful for THIS sound, and use each knob in the code. The lists below give the usual knobs in their usual order. Keep this order for the knobs that you use. If a knob does not fit the sound, use a different knob of the same page. Each knob has a different label.
- TEXTURE: the color and the structure of the raw sound, the main source first: wave mix, detune, sub, FM amount, noise, body, strike position, tune, grain size. Write it in "voice", before the filter. Not a filter, not a level.
- SHAPE: envelopes, with iK5 to iK8 in "voice". A held sound: Attack, Decay, Sustain, Release. A struck or plucked sound: Attack, Decay, then two of Mute, Release, Bend time, Hold. Drums: one decay for each group of drums that plays, then the time or the depth of the pitch bend. A texture or a very long note: Attack, Release, then the depth and the rate of a slow movement of the level (Swell, Swell rate). Release does nothing if p3 ends the sound, as in wgflute, wgclar, marimba, vibes and the shaker models: use Fade, Hold or Vibrato delay.
- EFFECTS: in "fx". The amounts of four effects, or of three and one more value of one of them (room size, repeats), directly after its amount. An amount of 0 is the dry sound. The order is drive, chorus, echo, room.
- FILTER: one filter that all notes use. Usual: Cutoff, Reso, then two more knobs, for example Env and Velocity, or Sweep and Rate, or Follow and Low cut. Env is how much the envelope opens the filter, and Follow is the same for the level. If the filter has an envelope or follows the velocity, write it in "voice". If not, write it in "fx" before the effects.
- A SYNTH IN "fx" (see "Mono synth with glide"): the voice sends only pitch and velocity. Write all four pages in "fx" with kK1 to kK16, and use no iK. Glide is a knob of TEXTURE. SHAPE sets the times and the levels of lagud. Its last value is 0, or the first note has no attack.
STARTING VALUES. The engine renders the first two bars with notes. It turns one knob at a time from its minimum to its maximum. The other knobs keep their starting values.
- Each knob must act on a note in these two bars. A drum with its own knob plays there, and a slow movement starts there.
- Give each knob a wide range.
- A knob is silent if its partner starts at 0 or at the end of its range. So an amount (Room, Echo, Sweep, Bend, Mute) starts at 0.1 or more if a different knob sets its size, its rate or its time.
- Cutoff starts at half of its maximum or lower, so that Reso, Env and Velocity have something to change. Knobs in Hz and s are logarithmic: the middle of 80 to 5000 Hz is 630 Hz. A bright sound (drums, hats, bells) can start higher.
- With a Decay knob, Sustain starts below 0.8, and Attack is short against the notes.
- A wave mix starts between 0.2 and 0.8 if a different knob changes only one of the waves.
- A layer (noise, clicks, second string) is as loud as the main sound at the maximum of its knob.
- The unit is Hz, s, %, x or none. A knob with % has values from 0 to 1: do not divide it by 100. Knobs in Hz and s need a minimum above 0, except a time to which you add a number: iK5 + 0.002.
- No knob makes the track silent at one end, and no knob makes it more than two times louder than its starting value does.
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
    case OpcodeFamily::module:
        return "Complete instruments with a rich sound, only in voice";
    case OpcodeFamily::resonator:
        return "Complete resonators, in voice and in fx. They give only the wet signal";
    case OpcodeFamily::moduleEffect:
        return "Complete effects, only in fx";
    }
    return {};
}

/// Functions of one value come together on one line, because their names tell everything.
bool needsNoExplanation(const OpcodeUsage& usage) {
    return usage.family == OpcodeFamily::math && usage.note.empty() && usage.outputs.empty();
}

bool isModule(OpcodeFamily family) {
    return family == OpcodeFamily::module || family == OpcodeFamily::resonator ||
           family == OpcodeFamily::moduleEffect;
}

void writeOpcodeList(std::ostringstream& text, bool modules) {
    text << "\nOPCODES. The arguments are in parentheses: the first letter is the rate, brackets contain "
            "optional "
            "arguments, and you must write the numbers as they are. The word after -> is the output. Without "
            "it, the opcode gives one audio signal. Always write all outputs. An i output needs i values in "
            "all arguments.\n";
    std::optional<OpcodeFamily> family;
    std::string simple;
    for (const OpcodeUsage& usage : opcodeUsages()) {
        if (!modules && isModule(usage.family))
            continue;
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

/// One line for each knob page: the range, the unit and the starting value of each knob.
void writeKnobs(std::ostringstream& text, const KnobList& knobs) {
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        const Knob& knob = knobs[i];
        if (i % kKnobsPerPage == 0)
            text << "\n" << name(pageOfKnob(static_cast<int>(i))) << ": ";
        else
            text << "; ";
        text << "kK" << i + 1 << " " << knob.label << " " << knob.min << " to " << knob.max
             << (knob.unit.empty() ? "" : " (" + knob.unit + ")") << ", " << knob.value;
    }
}

void writeRecipe(std::ostringstream& text, const Recipe& recipe) {
    text << "\n" << recipe.description;
    writeKnobs(text, recipe.part.knobs);
    text << "\nvoice:\n" << codeSection(recipe.part.code, "voice");
    text << "\nfx:\n" << codeSection(recipe.part.code, "fx") << "\n";
}

void writeTechnique(std::ostringstream& text, const Recipe& example) {
    text << "\n" << example.description << "\nvoice:\n" << codeSection(example.part.code, "voice") << "\n";
    if (const std::string fx = codeSection(example.part.code, "fx"); !fx.empty())
        text << "fx:\n" << fx << "\n";
}

} // namespace

std::string makeReferenceText(bool modules) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << kIntroduction;
    if (modules)
        text << kSoundSource;
    writeOpcodeList(text, modules);
    for (const RuleParagraph& paragraph : kSoundRules)
        text << (modules || paragraph.withoutModules.empty() ? paragraph.text : paragraph.withoutModules);
    text << kKnobRules;
    text << "\nTESTED EXAMPLES. The lines of the knobs have the minimum, the maximum, the unit and the starting "
            "value:\n";
    for (const Recipe& recipe : referenceRecipes())
        writeRecipe(text, recipe);
    text << "\nThese examples show only a technique. A track also needs the sixteen knobs.\n";
    for (const Recipe& example : techniqueExamples())
        if (modules ? !example.isReplacedByModules : !example.usesModules)
            writeTechnique(text, example);
    return text.str();
}

} // namespace octet::csound
