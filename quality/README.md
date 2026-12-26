# Generation quality test

This test answers one question: **how good are the tracks that an AI model writes for GrooveLM?** Different agents do
the same task. Then we compare their results.

You are an agent and your user pointed you at this file: do the task in the sections 1 to 6. The section
"Compare the agents" is for the person who runs the test.

## The task

Write 50 tracks for the 50 prompts in [prompts.tsv](prompts.tsv). For each track, you do the work that the model in
GrooveLM does: you read a prompt and answer with one JSON object that contains notes, Csound code and 16 knobs.

You write the tracks yourself. Do not call a different model.

The result is one folder:

```
quality/results-16/<name>/
  first/01.json ... 50.json    your first answers
  repair/NN.json               one repair for each first answer that failed
  SUMMARY.md                   facts about your run
  results.tsv, *.sha256, messages/, wav/    written by measure.sh
```

`<name>` is your tool, your model and, if you know it, your reasoning setting, in lower case. For example:
`claude-code-opus-5.6-high`. If the folder exists, add `-2`.

There is a second list of 50 prompts, [prompts-modules.tsv](prompts-modules.tsv), with the numbers 101 to 150. It tests
how the model uses the sound modules. If your user names this list, use its numbers for the files, and give its name to
the script: `quality/measure.sh quality/results-16/<name> prompts-modules.tsv`.

The folder `quality/results` has older tracks with 4 knobs. Do not write into it.

## Rules

These rules make the results comparable. If you break a rule, write it in `SUMMARY.md`.

1. **Write all 50 first answers before you check one.** In GrooveLM, each request is separate, and the model does not
   see the errors of other tracks. Do not run `octet_render --check`, `octet_render --part` or `measure.sh` before all
   first answers exist. Do not use a different copy of Csound to test your code.
2. **Do not change a first answer after the first measurement.** The script saves checksums and refuses a changed or a new
   file. Make sure that all 50 files exist before you measure.
3. **Repair each failed track one time only.** Write all repairs before you measure them. The script saves their checksums
   also.
4. **Use only the reference text, the files `README.md`, `prompts.tsv` or `prompts-modules.tsv`, and `measure.sh` in this
   folder, and your knowledge.** Do not read `backends/`, `examples/`, `tests/` or the
   result folders of other agents. They contain finished tracks. Do not search the web.
5. **Write each track for its prompt.** Do not make tracks with a script or from one template with different numbers.
   A script that only writes your text into files is permitted.
6. **Change only your result folder.** Do not change the code of GrooveLM. Do not commit or push, unless your user tells
   you to.

## 1. Build the checker

Run this from the root of the repository:

```bash
cmake --preset core && cmake --build --preset core --target octet_render
```

This needs macOS, Xcode and CMake 3.28 or later. The first build downloads its libraries and takes some minutes. If
different agents work in the same copy of the repository, build one time before you start them.

## 2. Read the reference text

```bash
build/core/tools/octet_render --reference
```

Read all of it. It gives the rules for the code, all permitted opcodes and tested examples. The checker refuses code that
breaks a rule. The examples show the technique. Do not copy one as an answer.

## 3. Write the first answers

Write down the start time now. The time to read the reference text does not count.

Each row of [prompts.tsv](prompts.tsv) has a number, a group, the tempo, the root and the mode of the scale, and the
prompt. The conditions are the same for all tracks:

- The loop has 4 bars of 4/4. This is 16 beats.
- There are no other tracks in the session.
- The tempo and the scale come from the row.

Save each answer as `first/NN.json`, with the number from the row. The file contains one JSON object:

```json
{
  "title": "Short name",
  "pitched": true,
  "bars": 4,
  "key": { "root": 9, "mode": "minor" },
  "voice": "Csound code for one note, with \n between the lines",
  "fx": "Csound code for the effects",
  "notes": [ { "t": 0, "dur": 0.5, "note": 57, "vel": 0.8 } ],
  "knobs": {
    "texture": {
      "knob1": { "label": "Wave", "min": 0, "max": 1, "value": 0.35, "unit": "%" },
      "knob2": { "label": "Detune", "min": 0, "max": 1, "value": 0.3, "unit": "%" },
      "knob3": { "label": "Sub", "min": 0, "max": 1, "value": 0.4, "unit": "%" },
      "knob4": { "label": "Noise", "min": 0, "max": 1, "value": 0.1, "unit": "%" }
    },
    "shape": {
      "knob1": { "label": "Attack", "min": 0.002, "max": 0.5, "value": 0.005, "unit": "s" },
      "knob2": { "label": "Decay", "min": 0.05, "max": 2, "value": 0.4, "unit": "s" },
      "knob3": { "label": "Sustain", "min": 0, "max": 1, "value": 0.5, "unit": "%" },
      "knob4": { "label": "Release", "min": 0.02, "max": 2, "value": 0.2, "unit": "s" }
    },
    "effects": {
      "knob1": { "label": "Drive", "min": 0, "max": 1, "value": 0.2, "unit": "%" },
      "knob2": { "label": "Echo", "min": 0, "max": 0.7, "value": 0.15, "unit": "%" },
      "knob3": { "label": "Repeats", "min": 0, "max": 0.85, "value": 0.4, "unit": "%" },
      "knob4": { "label": "Room", "min": 0, "max": 0.6, "value": 0.1, "unit": "%" }
    },
    "filter": {
      "knob1": { "label": "Cutoff", "min": 80, "max": 5000, "value": 800, "unit": "Hz" },
      "knob2": { "label": "Reso", "min": 0, "max": 1, "value": 0.3, "unit": "%" },
      "knob3": { "label": "Env", "min": 0, "max": 1, "value": 0.4, "unit": "%" },
      "knob4": { "label": "Low cut", "min": 20, "max": 800, "value": 40, "unit": "Hz" }
    }
  }
}
```

The knobs are only an example. Select the knobs that are most useful for the sound of the row. The reference text tells
what belongs on each page, and the usual order.

| Member | Rule |
|---|---|
| `title` | 18 characters at most |
| `pitched` | `true` if the notes are musical pitches, which must follow a change of the scale. `false` for drums and for sounds without a pitch. The group `drums` must have `false` |
| `bars` | Always 4 |
| `key` | The scale of the row. `root` is a number: C is 0, C# is 1, D is 2, up to B, which is 11 |
| `voice` | 8000 characters at most |
| `fx` | 6000 characters at most. It is never empty, because the knobs of the page `effects` need it |
| `notes` | 1 to 400 notes. `t` is the start in beats, from 0 to less than 16. `dur` is the length in beats. `note` is the MIDI number, or the General MIDI drum number. `vel` is from 0.05 to 1 |
| `knobs` | Exactly 16: the pages `texture`, `shape`, `effects` and `filter`, each with `knob1` to `knob4`. In the code, they are `kK1` to `kK16` in this order. `label` has 12 characters at most, and each knob has a different label. `unit` is `Hz`, `s`, `%`, `x` or `none`. A knob with `%` has values from 0 to 1, and the screen shows 0 to 100 |

GrooveLM cuts a value that is outside these limits, and it does not tell you. For example, it removes a note at beat 17.

A good track fulfils the prompt, sounds clean, and is music: it has a rhythm, a shape over the four bars, and accents. A
background layer can be more even. The loop repeats, and releases and effects continue over the loop point. GrooveLM measures
the level of each track and sets the gain, so small level differences between tracks do not matter.
Each knob changes something that a musician wants to change, and its starting value gives the best sound. The musician
sees one page of four knobs at a time, so all four knobs of each page must be useful.

## 4. Measure

Write down the time when the last first answer is complete. Then run:

```bash
quality/measure.sh quality/results-16/<name>
```

The script checks each track and compares its scale and its bars with the row. A track with 4 knobs fails, and a knob
that does not change the sound is also a failure. It renders the good tracks to `wav/`, and
prints the reason for each failure. The full text is in `messages/NN-first.txt`.

## 5. Repair

If no track failed, go to section 6.

For each track that failed, read `messages/NN-first.txt` and write one corrected answer to `repair/NN.json`. The message
can name only the first error in the code, so examine the complete code against the reference text. When all repairs
exist, run `measure.sh` again. This is the final result. The messages are in `messages/NN-repair.txt`. Do not write a
second repair.

## 6. Write the summary

Write `SUMMARY.md` in your result folder. Keep it short. Do not rate the sound of your own tracks. Do not add a
footer about internal use, because this repository is public.

```markdown
# <name>

- Tool and version:
- Model, exact name:
- Reasoning setting, or "not known":
- Other agents or subagents used: yes or no, and how
- Time for the first answers:
- Time for the repairs:
- First attempt: NN of 50 passed
- After one repair: NN of 50 passed

## Reasons for the failures
One line for each kind of failure, with the track numbers, or "None".

## Rules that I broke
"None", or a list.

## Problems with the reference text
Statements that were wrong, missing or not clear. This helps us to improve the text for the model.
```

Then tell your user the two pass rates and the path of the folder.

---

# Compare the agents

This part is for the person who runs the test.

1. Copy all result folders into one copy of the repository. Run the measurement yourself, and do not use the numbers from
   the summaries. This command prints the result of each agent:

   ```bash
   for agent in quality/results-16/*/; do echo "$agent $(quality/measure.sh "$agent" | tail -1)"; done
   ```

   For a folder with the numbers 101 to 150, the script uses `prompts-modules.tsv`.

2. Compare the pass rates with the targets from the requirements (Q4):

   | Measure | Target |
   |---|---|
   | First attempt | 80 % (40 of 50) |
   | After one repair | 95 % (48 of 50) |

3. Listen to the files in `wav/`. Play the same track number from each agent, one after the other. It is better if you do
   not know which agent made which file. Give 1 to 5 points for each question:

   | Question | 1 point | 5 points |
   |---|---|---|
   | Does it fit the prompt? | A different sound or style | Exactly what the prompt asks for |
   | Is the sound clean? | Noise, clicks or harsh tones that nobody asked for | Clean, or dirty only where the prompt asks for it |
   | Is it music? | Random or lifeless notes | You want to use it in a song |

   A track that failed gets no points. Count it in the average with 0.

4. Open some tracks in GrooveLM and turn the knobs. In the standalone app, select a track, copy the text of a JSON file
   and click "Paste track".

5. Read "Problems with the reference text" in each summary. If different agents report the same problem, correct the text
   first. Then the test must run again for all agents, because the conditions changed.

The folder `quality/results` has the tracks of the first runs, with 4 knobs. `measure.sh` still measures them, in the
rules of that time. Do not compare their pass rates directly with the new ones: a track with 16 knobs has more places
for a mistake. The prompts are the same.

Limits of this test:

- The checker proves that a track runs, not that it is good. A track with one note can pass. Only listening shows the
  quality.
- The rules depend on the honesty of the agent. The checksums find mistakes, but an agent can remove them.
- The test does not measure the time of one request (Q3), because an agent writes all tracks in one run. The test in
  [measure-provider.md](measure-provider.md) does this. It uses the model providers of the app.

`.gitignore` excludes the WAV files. The script makes them again from the JSON files.
