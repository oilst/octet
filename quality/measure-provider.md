# Measure a model provider

`octet_generate` measures a model provider with the same code as the app. It answers two questions:

| ID | Question | Target |
|---|---|---|
| Q4 | How many tracks pass the check? | At least 80 % on the first try and at least 95 % after one repair |
| Q3 | How long does the user wait? | No target. The program records the time and shows it |

For each prompt, the program starts a new session with one empty track and generates the track. The session has the tempo
and the scale of the prompt. The steps are the steps of the app: a model reads the prompt and replaces the names of
artists and songs, the model writes the part, and GrooveLM checks it. If the check fails, the model repairs the part one
time.

The test in [README.md](README.md) is different. There, an agent writes all tracks in one run. That test does not show the
time of one request, and it does not use the providers of the app.

## The gate of phase 2

The gate is one run with 60 prompts and Claude Opus 5.6 through the Claude API.

| File | Prompts | Why |
|---|---|---|
| [prompts.tsv](prompts.tsv) | 01 to 50 | The prompts of the quality test. The reference text for the model was corrected after failures with these prompts, so their result can be too good |
| [prompts-gate.tsv](prompts-gate.tsv) | 51 to 60 | New prompts. Nobody used them to correct the reference text. Two of them have the name of an artist or a song |

The gate passes if all 60 prompts together have 80 % on the first try (48 tracks) and 95 % after one repair (57 tracks).
The report also shows each file separately. Compare the two lines: if the new prompts are much worse, the reference text
is good only for the known prompts. Ten prompts are few, so one track changes their line by 10 %.

These rules apply:

- A knob that does not change the sound is a failure of the first try, also if the other 15 knobs are good. In the app,
  this part plays at once, and the model repairs it in the background.
- The part that counts "after one repair" is the repaired part, or the first part if the first try was good.
- If an answer of the model has a wrong format or is empty, the provider of GrooveLM can ask the model one more time.
  The app does not show this. The track then fails the first try, and the second answer is its one repair.
- A prompt without an answer is a failure.
- A track from a different model is a failure for the gate, also if it is good. The rates in the report do not change.
- A run that is not complete never passes.
- The time is not a part of the gate.

Do not correct the reference text and then use the same new prompts again. Write new ones for the next gate.

## Run the gate

The run sends real requests and costs money. It needs macOS and a key for the Claude API.

1. **Set a spending limit.** Open the [Claude Console](https://platform.claude.com) and set the monthly spending limit to
   20 dollars. If your account pays with credits, buy only the credits that you want to use, and turn off the automatic
   reload. The limit of the provider is the only safe limit for the money. `octet_generate` limits the number of requests,
   but it does not know the price.
2. **Store the key in GrooveLM.** Open GrooveLM and click the state of the model in the header. Select "Claude API",
   paste the key and click "Save key". The key goes into the keychain of macOS. Build the apps first, see
   [Build](../README.md#build). You do not need this step if you use `--key-from-stdin` in the steps 4 and 6.
3. **Build the program.** Run this from the root of the repository:

   ```bash
   cmake --preset core && cmake --build --preset core --target octet_generate octet_render
   ```

4. **Do a small run.** It shows that the key works, and what a track costs:

   ```bash
   build/core/tools/octet_generate --provider claude --model claude-opus-5-6 --prompts quality/prompts.tsv --limit 3 \
       --output build/measure/small
   ```

   macOS asks if `octet_generate` can use the key, because a different program saved it. Type the password of your Mac and
   click "Allow". "Always Allow" also works, and macOS then does not ask again for this build of the program.
   If you do not want this dialog, use `--key-from-stdin`. The program then asks for the key.
5. **Examine the cost.** Read the tokens at the end of the report and the cost in the Claude Console. The gate has 20 times
   as many prompts. If the cost of the small run times 20 is near your limit, stop here.
6. **Run the gate.** `caffeinate -i` keeps the Mac awake:

   ```bash
   caffeinate -i build/core/tools/octet_generate --provider claude --model claude-opus-5-6 \
       --prompts quality/prompts.tsv --prompts quality/prompts-gate.tsv --output build/measure/gate-1
   ```

   One generation stops after 150 seconds, so the run takes 2.5 hours at most. Let the program work alone, because other
   programs can make the check of the processor load fail.
7. **Read the last lines of the report.** "Gate, ...: passed." is the result.

Before the first request, the program prints the provider, the model, the number of prompts and the highest possible
number of requests. Press Control and C if something is wrong. The results of the complete tracks stay in the folder, but
there is no report then.

## The number of requests

| Requests | For |
|---|---|
| 1 | Reading the prompt (names of artists and songs). With the Claude API and OpenRouter, Claude Haiku 5.5 does this |
| 1 | Writing the part |
| 0 or 1 | The repair |

The 60 prompts thus need 120 to 180 requests. If the service has a problem or if an answer has no usable format, the
provider of GrooveLM can send a request again. These requests count also.

The program never sends more requests than `--max-requests`. The default is 250. It starts a prompt only if three requests
are left. If it stops for this reason, the report says "THE RUN IS NOT COMPLETE".

The program also stops early if you must sign in, or if three prompts in sequence get no part.

## Read the result

The program prints a line for each track, and this report at the end:

```
                      Prompts   First try         After one repair   First part plays  End
prompts.tsv           50        43 of 50 (86 %)   49 of 50 (98 %)    40.0 s            42.0 s
prompts-gate.tsv      10        8 of 10 (80 %)    9 of 10 (90 %)     41.0 s            44.0 s
All                   60        51 of 60 (85 %)   58 of 60 (97 %)    40.0 s            42.0 s

59 of 60 (98 %) of the tracks play. The times are medians of these tracks. 90 % of them: first part in 60.0 s, end in 90.0 s.

Silent knobs          Texture   Shape     Effects   Filter
First try             2         3         1         0
At the end            0         1         0         0

Gate, 80 % on the first try and 95 % after one repair, without the time: passed.
```

These numbers are an example and not a measurement.

- "First part plays" is the time from Generate to the first sound. A part with a knob that does nothing plays before its
  repair. A part that fails the check does not play, so this time then includes the repair.
- "End" is the time until the generation is complete, with the repair.
- "Silent knobs" shows for each knob page how many knobs did nothing. "First try" counts the first parts, and "At the
  end" counts the parts that play. A part that failed the check has no such result, so its knobs are not in the numbers.
- After the gate, the report has the number of requests and the tokens of each model. OpenRouter also tells the price. The
  agent tool does not tell the tokens.
- "Tracks from a different model" means that the provider gave a request to a different model than the one you selected,
  for example because the first one refused it. The gate counts these tracks as failures. The column "model" in
  `results.tsv` shows them.

The output folder contains:

| File | Contents |
|---|---|
| `report.txt` | The report |
| `results.tsv` | One line for each prompt: the checks, both times, the time of each phase in seconds, the model, if it used the audio clip, the problem of the first try and the last message of the track |
| `NN.json` | The part that plays at the end. In the standalone app, copy the text and click "Paste track" to hear it |
| `raw/NN-0.json` | The answer to the first request: the prompt without the names of artists and songs |
| `raw/NN-1.json` | The first part, as the model wrote it. If the first answer had no usable format, this is the second answer |
| `raw/NN-2.json` | The repair, if there was one |

Look at `raw/55-0.json` and `raw/56-0.json` after the gate. The names of the artist and the song must not be there (G2).
The program does not check this.

To examine a failure, read the column "first problem" and the file `raw/NN-1.json`. This command repeats the check. It
also reports a failure for a knob that does nothing. `--knobs 16` refuses an answer with 4 knobs, as the app does:

```bash
build/core/tools/octet_render --check build/measure/gate-1/raw/07-1.json --tempo 100 --knobs 16
```

Two differences from `measure.sh`: the program does not compare the scale, the bars and the type of the track with the row,
because the app sets the scale and the bars. It also does not write WAV files. This command makes one:

```bash
build/core/tools/octet_render --part build/measure/gate-1/07.json --tempo 100 -o 07.wav
```

Give the tempo from the row of the prompt in both commands, because the part does not contain it.

The check does not measure how good a track sounds. Only listening shows this.

## Test OpenRouter

This test shows only that OpenRouter works. It is not a measurement, and it cannot pass the gate.

1. Make a key at [OpenRouter](https://openrouter.ai). Give the key a small credit limit.
2. Open GrooveLM and click the state of the model in the header. Select "OpenRouter", paste the key and click "Save
   key". As for the gate, `--key-from-stdin` is the way without the app.
3. Generate two tracks:

   ```bash
   build/core/tools/octet_generate --provider openrouter --prompts quality/prompts-gate.tsv --limit 2 \
       --output build/measure/openrouter-1
   ```

   macOS asks for permission again, because each provider has its own key.
4. The test is good if both tracks play.

## Test the agent tool

Build the apps first, see [Build](../README.md#build), and open GrooveLM Companion. Its window must show that you are signed
in. The GrooveLM app can replace it if Antigravity is selected there. The requests use the plan of your agent tool. Then run:

```bash
build/core/tools/octet_generate --provider agent --prompts quality/prompts.tsv --limit 3 --output build/measure/agent-1
```

## Test the audio clip

The options `--audio`, `--audio-mode` and `--send-audio` give all prompts the same audio clip. A run with a clip is never
the gate. [test-audio.md](test-audio.md) has the commands and tells what each one sends.

## Test the knob pages

[test-knob-pages.md](test-knob-pages.md) has the commands for the first runs with 16 knobs. Do them before the gate.

## Options

| Option | Effect |
|---|---|
| `--prompts FILE` | You can give it more than one time. A number can be in only one of the files |
| `--model ID` | A different model. Without it, the program uses the default of the provider. A wrong name prints a list |
| `--only 1,5,9` | Only the prompts with these numbers |
| `--limit N` | Only the first N prompts of all files together |
| `--max-requests N` | The program never sends more requests |
| `--parallel N` | Up to 4 prompts at the same time |
| `--audio FILE` | A WAV file with 44.1 kHz. Its first 30 seconds are the clip of all prompts. The model gets the measured values |
| `--audio-mode MODE` | `match` (default) or `imitate` |
| `--send-audio` | The model also gets the audio. Without it, no audio goes out. The program refuses it for a model that accepts no audio |
| `--without-modules` | The reference text does not have the sound modules. Only for the comparison in [F9](../docs/specs/F9-module-instructions.md#the-proof) |
| `--key-from-stdin` | For the Claude API and OpenRouter: the program asks for the key and does not show it |

There is no option for the key itself, because other users of the computer can see the arguments of a program.

`--parallel` makes the run shorter. The checks then run at the same time, and the provider can slow down, so the times are
longer than in the app. For the gate, use the default, which is one prompt after the other.
