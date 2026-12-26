# F9: Teach the model to use the sound modules

The [common rules](README.md) apply. [F8](F8-sound-modules.md) has the modules. This spec has the text that the model
gets, the proof that the text works, and the points at which the owner must listen.

## Goal

The model knows each module, selects one if it fits the prompt, and uses plain Csound if that is better. The tracks
sound better than today, and they pass the check as often as today.

A module is a means and not a goal. A high number of modules in the answers is not a success if the owner prefers the
tracks without them.

**State:** the text, the entries, the recipes and the 50 prompts are built. The owner rated 49 tracks of a first test, see
[Status](../status.md#sound-modules-f8-f9). These tracks have 4 knobs. No model used the modules in a track with 16 knobs
yet. The comparison A and B with a real model and the three listening sessions are open. The new table of
`octet_generate` and its test are also open: today, only `quality/count-modules.py` counts the modules, and it reads only
the folders of `quality/measure.sh`. The 50 prompts and their tracks were used to correct the text, so a new proof needs
new prompts.

## Decisions

| Decision | Source |
|---|---|
| The model gets good instructions for all modules and uses a module if it makes sense | owner |
| All text is in the reference text of the backend. Reason: it is the same for each request, so the provider keeps it in its cache. A selection of modules for each prompt would remove this advantage and add a request | spec |
| Three layers: a table for the choice, one entry for each opcode, and tested examples. Reason: a study with settings of effects found that examples gave the largest improvement, and that the code of the effect alone could make the result worse ([Doh and others, 2025](https://arxiv.org/html/2505.20770v2)) | spec |
| Each number and each word about the sound comes from a measurement or from a listener, not from memory. The present [OpcodeGuide.cpp](../../backends/csound/src/OpcodeGuide.cpp) uses the same rule | spec |
| A comparison of the present text (A) with the new text (B) decides if the modules go into a release | spec |
| The owner listens three times. All other work needs no ears | spec |

## The text

### 1. The choice

A new section "SOUND SOURCE" comes directly before the list of the opcodes. It has one line for each kind of sound, for
example "Dub, house or techno chord, stab: syn_chord with a short filter envelope, then fx_echo and fx_hall". The last
line names the sounds for which the other opcodes are better. The rules for the modules come after these lines. The text
is in [ReferenceText.cpp](../../backends/csound/src/ReferenceText.cpp).

### 2. One entry for each opcode

The entries use the present `OpcodeUsage`. Each note has the same order: the character, what each argument does with its
useful range, and the fault that a model makes. 500 bytes is the limit for one entry. `syn_sixfm` can have 750 bytes,
because it lists its 32 patches. The entries are in [OpcodeGuide.cpp](../../backends/csound/src/OpcodeGuide.cpp).

Two rules come before the entries:

- "A module that plays chords needs one note for each chord. Select a chord that has only notes of the scale. In A minor,
  m9 fits on A and D, but not on E. If no chord fits, write the notes one by one with a different source."
- "kamp is the peak. Multiply by your envelope: `aenv * syn_chord(1, iFreq, 5, 0.4, 0.33)`."

### 3. Tested examples

Eleven short examples in [Recipes.cpp](../../backends/csound/src/Recipes.cpp) show the modules. Before
[F7](F7-knob-pages.md#together-with-f8-and-f9), there were 11, and each one was a complete recipe with 4 knobs. The
first test of the owner used the text with these 11 recipes.

| Example | Modules | Shows |
|---|---|---|
| Dub chord | `syn_chord`, `fx_space` | Filter envelope, drive in "fx", echo with a filter in its loop |
| Marimba | `syn_struck` | `p3` as the ring time |
| Bowed glass | `syn_bowed`, `fx_space` | A long note with a release |
| Breath pipe | `syn_blown` | Level of breath and tone |
| Grain pad | `syn_grains`, `fx_texture`, `fx_plate` | Dry and wet, a slow movement |
| Dusty stab | `syn_chord`, `fx_echo`, `fx_hall`, `fx_tape` | The order of the effects |
| Pulsing chord | `syn_strings`, `fx_vocoder` | An effect with two inputs |
| Machine | `syn_kick`, `syn_snare`, `syn_hat` | A choice from `iNote` |
| String halo | `syn_pluck`, `res_strings` | A resonator in "fx" |
| Talking bass | `syn_vowel` | A vowel that moves in each note |
| Rain | `syn_dust`, `syn_noise` | A texture without a pitch |

Each example has plain numbers and no knob, so that it cannot contradict the 16 knobs of F7. It passes the check, and a
reset is equal to a new load. The five complete recipes of F7 show the knobs. They use no module.

### The size of the text

Before F7 and F9, the reference text had 32,269 bytes. A model in the list of OpenRouter has a context of at least 80,000
tokens, so a request can have 48,000. The largest requests are near this limit, see
[F7](F7-knob-pages.md#the-size-of-a-request). For this reason:

- The text with the modules is about 22,300 bytes longer than the text without them. The examples must be short.
- The text with the modules does not have the five examples that a module replaces, for example "Granular pad" and
  "Bowed". The text without the modules has them.
- A test fails if the reference text has more than 62,500 bytes. Before [F10](F10-more-modules.md), the limit was
  56,000.
- If the largest request does not fit, lower `kMaxHarmonyBytes` first. Do not cut the recipes first.

## Facts before words

The tool `octet_modules_map` of F8 measures each module. For each argument, it renders 9 values. The other arguments
have three different settings. It writes one table for each module:

| Value | Tells the model |
|---|---|
| Pitch in cents | Which settings are in tune |
| Spectral centre and bandwidth | From when a sound is dark, bright or thin |
| Time to -20 dB and -60 dB | Decay in seconds for each `kdecay` |
| Level | Settings that are almost silent |
| Distance to harmonic partials | From when a sound is metallic |
| Change between two values | Ranges in which nothing happens, and steps |

Then a person or a model writes the entry from the source code and this table. A script compares each number in the entry
with the table. The words for the character ("glass", "wood", "hollow") are the only part that needs ears.

## The proof

### Prompts

[prompts-modules.tsv](../../quality/prompts-modules.tsv) has 50 new prompts, with the numbers 101 to 150. Three of them come from the owner. The groups in
the file are the kinds of music, not the groups below. The plan of the comparison needs these groups:

| Group | Prompts | Expectation |
|---|---|---|
| fits | 24 | At least one module of the correct family |
| open | 8 | Both ways are correct |
| plain | 8 | No module, for example "a clean sub bass with only a sine" |

Write the prompts before the text of the instructions, and do not use them to correct the text. For corrections, use the
50 prompts of [prompts.tsv](../../quality/prompts.tsv). For a second proof, write new prompts.

### Automatic values

`octet_generate` makes the tracks two times with the same model: A with `--without-modules`, and B without this option.
The report gets a new table (not built yet):

| Value | Target for B |
|---|---|
| First try passes the check | At least 80 % (Q4), and not more than 5 points below A |
| After one repair | At least 95 % (Q4) |
| Group "fits" uses a module of the correct family | At least 75 % |
| Group "plain" uses no source module | At least 75 % |
| Failures because of a module, by opcode | No opcode has more than two. If one has more, correct its entry |
| Average load of a part | Less than 10 % of one core |

The two runs need at least 160 requests (80 tracks with two requests each) and up to 240 with all repairs. This costs
money, so the owner starts them, as for the [gate](../../quality/measure-provider.md). Do a small run with 5 prompts
first.

## Where the ears are necessary

The computer can show that a sound is in tune, clean, stable and different. It cannot show that a sound is beautiful.
The owner listens at three points. The times are estimates from the number of files and their length.

| Session | When | Task | Time |
|---|---|---|---|
| 1. Recipes | After F8 step 6 | For each of the eleven examples with a module, select the best of three variations, or refuse all three | 30 minutes |
| 2. Blind comparison | After the two runs | Hear 30 pairs, A and B in a random order without names. Select the better track, or "equal" | 45 minutes |
| 3. FM patches | F8 step 8 | Select 32 of about 60 patches | 30 minutes |

Session 1 is the most important one. The model copies the taste of the examples, so good examples have more effect than
long descriptions.

`tools/listening_page.py` makes a page for each session from a folder of WAV files. The page:

- plays the files with the same loudness, with the keys 1, 2 and 3
- shows the prompt, but in session 2 not the text version
- has a field for a short comment, for example "too bright"
- saves the answers in a TSV file, which goes into `quality/results`

The page is a file on the computer. It sends nothing.

**The result of session 2:** B wins if the owner prefers it in at least 60 % of the pairs that are not "equal", and if
at least 20 pairs are not "equal". If B wins, the modules stay on. If B does not win, the comments tell which entries to
correct, and a new proof with new prompts follows. The modules stay off in the reference text until then.

### Can a model listen in place of the owner?

Not at first. After F5, GrooveLM can send audio to a model. Give this model the 30 pairs of session 2 after the owner. If it
agrees with the owner in at least 80 % of the pairs that are not "equal", use it for later corrections. The owner then
listens only before a release. If it agrees less, do not use it: a score that does not agree with the owner would move
the text in the wrong direction.

## Tests

| File | Tests |
|---|---|
| `tests/csound/examples_test.cpp` | The tests of the short examples also cover the eleven examples with a module |
| `tests/csound/opcode_guide_test.cpp` | Each module has an entry of 500 bytes at most, and `syn_sixfm` of 750. The entry names each argument. Each module of the section "SOUND SOURCE" exists |
| | With the option `modules` off, the text has no name with `syn_`, `res_` or `fx_`. It is not the same text as before F9: it has the general corrections of F9 for two bands, for `mpulse` in hand drums and for a loud reverb, and the knobs of F7 |
| | The reference text has 62,500 bytes at most |
| | No text for the model that writes a sound has the name of an original or of its author. Only the request for an explanation has them ([F12](F12-explain.md)) |
| `tests/integration` | Not built yet: the report counts the modules in a part, by family and by section |

## Work steps

1. Write `prompts-modules.tsv`. Do this first, so that the prompts do not follow the instructions.
2. After F8 step 4, write the entries for the sources of Plaits from the facts. Then complete them for each group of
   modules that F8 adds.
3. Add `--without-modules` (built) and the new table (not built yet) to `octet_generate`.
4. Write `listening_page.py`.
5. Write three variations of each recipe. Owner: session 1.
6. Write the section "SOUND SOURCE". Correct it with the 50 known prompts.
7. Owner: start the runs A and B. Then session 2.
8. Correct the entries, or put the modules into the release. Correct status.md and features.md.

## Not in this version

- Two different texts for small and for large models.
- An automatic search for the best text.
- A library of finished sounds from which GrooveLM selects one for the prompt. One study found that such a search had a
  higher score than direct generation, but the score came from a model that also made the library
  ([Gupta, 2026](https://arxiv.org/html/2607.00309v1)). The recipes are a small step in this direction.

## Open facts

| Fact | How to examine it |
|---|---|
| The model selects a module because it fits, and not because the text is long | The group "plain" |
| The examples do not make all tracks sound equal | In session 2, note pairs that sound like a recipe. If there are more than 5, change the recipes |
| A small model, for example Claude Haiku, also uses the modules correctly | A third run with 40 prompts. In the earlier [quality test](../../quality/README.md), it had more silent knobs than the large models |
| "Adapt current sound" keeps a module | 5 tracks with the prompt "darker". The new code must use the same source |
