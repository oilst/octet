# Test the knob pages with a real model

This test answers the open questions of [F7](../docs/specs/F7-knob-pages.md#to-examine-first) about answers with 16
knobs. The tests of the repository use a script in the place of a provider, so they cannot answer them. Only the owner
starts these runs, because they use the accounts and the money of the owner.

| Section | Question | What it uses |
|---|---|---|
| 1 | - | Nothing. It builds the programs |
| 2 | Does each provider accept a schema with `$defs`? | 2 or 3 requests for each provider: money at the Claude API and at OpenRouter, the plan of Antigravity |
| 3 | Does a large model write 16 useful knobs, in the usual order? | Money at the Claude API: 20 to 30 requests |
| 4 | Is the answer better if `knobs` comes before `voice`? | Money at the Claude API: 20 to 30 requests |
| 5 | Is the rate of a large model still good with all prompts? | Money at the Claude API: 100 to 150 requests |
| 6 | Does a small model still reach 80 percent? | Money at the Claude API: 100 to 150 requests |
| 7 | Does Adapt move the four knobs of an old sound to the correct pages? | Money, or your plan: 20 to 30 requests |

Do the sections in this sequence. If section 2 or 3 has a bad result, correct the text or the schema first. The sections
5 and 6 cost the most.

What goes out: the prompt, the tempo and the scale of the row, and the instructions of GrooveLM. No audio goes out. In
section 7, the request also has the code, the notes and the knobs of the track.

What it costs: the program does not know the price of the Claude API. For each track, the instructions and the schema
have about 59,000 bytes. This is about 20,000 tokens, calculated with 3 bytes for each token. The same instructions can
come from the cache of the provider in the next request, which costs less. The answer costs more for each token than the
input. So do section 3 first and look at its price: section 5 costs about 5 times as much.

## 1. Prepare

Run all commands from the root of the repository, in one terminal window. This section sends nothing.

1. Set a spending limit for the Claude API and a credit limit for the key of OpenRouter, for example 20 and 5 dollars.
   [Run the gate](measure-provider.md#run-the-gate) tells how. These limits are the only safe limits for the money.
2. Store the keys in GrooveLM, or use `--key-from-stdin` in each command.
3. Build the programs:

   ```bash
   cmake --preset core && cmake --build --preset core --target octet_generate octet_render
   ```

4. For Antigravity, build the app from the same source, see [Build](../README.md#build). Quit all other copies of
   GrooveLM. Open the new GrooveLM app and select Antigravity in the model settings. The state must be "connected". Keep
   the app open during the test.
5. Choose ten prompts, one or two from each kind of sound:

   ```bash
   ten=1,6,11,16,21,26,31,36,41,46
   ```

## 2. The schema with `$defs`

This answers: "Each provider accepts an object with `$defs`. This is most uncertain for OpenRouter and for the agent
tool".

1. Send one prompt to each provider:

   ```bash
   for provider in claude openrouter agent; do
     build/core/tools/octet_generate --provider $provider --prompts quality/prompts.tsv --limit 1 --max-requests 3 \
       --output build/measure/knobs/schema-$provider
   done
   ```

2. Show the results. The columns are the first try, the repair, the model, the first problem and the message:

   ```bash
   for provider in claude openrouter agent; do
     echo "$provider"; sed 1d build/measure/knobs/schema-$provider/results.tsv | cut -f 4,5,14,16,17
   done
   ```

3. Look at the form of each first answer. The command prints `object` if the provider used the schema:

   ```bash
   jq -r '.knobs | type' build/measure/knobs/schema-*/raw/01-1.json
   ```

| Result | Meaning |
|---|---|
| `pass`, and the form is `object` | The provider accepts the schema |
| A message that the request or its schema is not correct | The provider refuses `$defs`. Use the schema without references for this provider. It has 5,453 bytes, see [F7](../docs/specs/F7-knob-pages.md#the-answer-of-the-model) |
| "must have the knob pages" or "has no knob page" in the first problem | The provider accepts the schema, but it does not force it. The repair can correct this. If it occurs in more prompts of section 3, use the schema without references |
| `array`, and `pass` | The tool ignored the schema, and the model wrote a list with 16 knobs. GrooveLM accepts this |
| `fail` with a problem in the code | The provider accepts the schema. The problem is a different one |

If you want to use other models at OpenRouter, do step 1 again with `--provider openrouter --model ID` and a new output
folder. A different company can have different rules for a schema.

## 3. A small run with a large model

This answers the first part of: "Models write 16 useful knobs, in the usual order". It needs 10 to 25 minutes.

1. Generate ten tracks:

   ```bash
   caffeinate -i build/core/tools/octet_generate --provider claude --model claude-opus-5-6 \
     --prompts quality/prompts.tsv --only $ten --max-requests 30 --output build/measure/knobs/large-10
   ```

2. Read the report. It has the pass rates, the times, the tokens, and a table with the silent knobs of each knob page.
   Look at the price in the Claude Console.
3. Show the labels of the knobs. Each line has the four knob pages of one track:

   ```bash
   jq -r '. as $part | [range(0; 16; 4) | $part.knobs[.:. + 4] | map(.label) | join(", ")]
          | $part.title + ": " + join(" | ")' build/measure/knobs/large-10/[0-9]*.json
   ```

4. Compare the labels with the lists of the reference text: `Attack` is Shape 1, `Cutoff` is Filter 1 and `Reso` is
   Filter 2. Look for labels that do not fit the page.
5. Listen to some tracks. Turn each knob from its minimum to its maximum. In the standalone app, copy the text of an
   `NN.json` file and click "Paste track".

| Result | What to do |
|---|---|
| 8 tracks or more pass on the first try, and all after the repair | Continue |
| One knob page has most of the silent knobs | Correct the text of this page in KNOBS or STARTING VALUES in [ReferenceText.cpp](../backends/csound/src/ReferenceText.cpp). Then do this section again |
| The time to the end is more than 100 seconds for most tracks | The limit is 150 seconds (G10). Write the time into the result, and choose a lower effort or a faster model |

Ten tracks are few. One track changes the rate by 10 percent.

## 4. The knobs before the code

This answers: "The answer is better if `knobs` comes before `voice` in the schema".

1. Build a second program in its own folder. The first command keeps a copy of the source, and the last one restores it:

   ```bash
   mkdir -p build/measure/knobs && cp core/src/GenerationPrompt.cpp build/measure/knobs/GenerationPrompt.cpp
   perl -0pi -e 's/("voice":\{"type":"string"\},"fx":.*?),("knobs":\{.*?"required":\["texture".*?false\})(\},"required":\["title","pitched",)"voice","fx","notes","knobs"\]/$2,$1$3"knobs","voice","fx","notes"]/' \
     core/src/GenerationPrompt.cpp
   git diff --stat core/src/GenerationPrompt.cpp
   cmake --preset core -B build/knobs-first && cmake --build build/knobs-first --target octet_generate
   cp build/measure/knobs/GenerationPrompt.cpp core/src/GenerationPrompt.cpp
   ```

2. Generate the same ten tracks with it:

   ```bash
   caffeinate -i build/knobs-first/tools/octet_generate --provider claude --model claude-opus-5-6 \
     --prompts quality/prompts.tsv --only $ten --max-requests 30 --output build/measure/knobs/large-10-knobs-first
   ```

3. Compare both reports: the pass rates, the silent knobs and the output tokens. Listen to the same number from both
   folders. Change the order in the code only if the result is clearly better. One track more or less is not a
   difference.
4. Delete the second build with `rm -r build/knobs-first`.

## 5. All prompts with a large model

This answers the second part of the question in section 3. It needs 1 to 2 hours.

```bash
caffeinate -i build/core/tools/octet_generate --provider claude --model claude-opus-5-6 \
  --prompts quality/prompts.tsv --max-requests 160 --output build/measure/knobs/large-50
```

The goal is the one of Q4: 40 of 50 on the first try, and 48 of 50 after one repair. The expectation from a calculation
is that 10 to 25 percent of the first parts have a silent knob. This run is not the gate. The gate also needs the ten
prompts of `prompts-gate.tsv`, and nobody must use these before.

The parts of this run also answer "The real load of 16 tracks with 16 knobs, and the time of the check on an older
computer". Copy the folder to an M1 and to an Intel Mac, and build `octet_render` there. This command sends nothing. It
prints the load and the time for each part:

```bash
for part in build/measure/knobs/large-50/[0-9]*.json; do
  time build/core/tools/octet_render --check $part --knobs 16 | grep 'processor load'
done
```

## 6. All prompts with a small model

This answers: "A small model still reaches 80 percent (Q4)".

```bash
caffeinate -i build/core/tools/octet_generate --provider claude --model claude-haiku-5-5 \
  --prompts quality/prompts.tsv --max-requests 160 --output build/measure/knobs/small-50
```

With 4 knobs, the small model had 84 percent on the first try. The calculation for 16 knobs gives about 64 percent. If
the result is below 80 percent, read the table with the silent knobs and the column "first problem" of `results.tsv`.
Correct STARTING VALUES first, and do the run again.

## 7. Adapt an old sound

This answers: "A model moves the 4 knobs of an old sound to the correct knob pages, and the sound stays".

`octet_generate` has no Adapt, so this section uses the standalone app. Use a new session for each part. If not, each
request also has a summary and the notes of the other tracks, and the ten results do not have equal conditions.

1. Copy the first old part, and look at its four labels:

   ```bash
   number=01
   pbcopy < quality/results/claude-code-fable/first/$number.json
   jq -r '[.knobs[].label] | join(", ")' quality/results/claude-code-fable/first/$number.json
   awk -F '\t' -v number=$number '$1 == number { print $3, "beats per minute" }' quality/prompts.tsv
   ```

2. Start a new session in GrooveLM. Set the tempo of the row. Select the empty track and click "Paste track".
3. Turn on "Adapt". Turn on "Keep composition". Write "darker" and click "Adapt".
4. Wait for the new version. It has the four knob pages. Find the four old labels on them.
5. Select version 1 and version 2 in the list, one after the other, and listen. The new version must be darker, and the
   rest of the sound must stay.
6. If the sound is very different, compare the code: open the register "Code" for both versions and click "Copy".
7. Do the steps 1 to 6 for the numbers 06, 11, 16, 21, 26, 31, 36, 41 and 46.

The result is good if at least 8 of the 10 parts have all four old knobs on a page that fits, and if the sound stays. If
not, correct the line about the four knobs in `kMoveOldKnobs` in
[GenerationPrompt.cpp](../core/src/GenerationPrompt.cpp).

## The results

Write the date, the model and the result of each section here. Correct F7 if a fact is wrong, and remove the fact from
"To examine first".

| Section | Date | Provider and model | Result |
|---|---|---|---|
| 2 | not examined | | |
| 3 | not examined | | |
| 4 | not examined | | |
| 5 | not examined | | |
| 6 | not examined | | |
| 7 | not examined | | |

At the end, delete the tracks with `rm -r build/measure/knobs`.
