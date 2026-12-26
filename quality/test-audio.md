# Test a request with audio

This test answers the open questions of [F5](../docs/specs/F5-audio-prompt.md#to-examine-first) about the audio clip of
a prompt. The tests of the repository use a script in the place of a provider, so they cannot answer them. Only the
owner starts these runs, because they use the accounts of the owner.

The runs use only clips that GrooveLM rendered. No recorded music and no voice goes to a provider.

| Section | Question | What it uses |
|---|---|---|
| 1 | - | Nothing. It makes the clips on the computer |
| 2 | Which session options does `agy acp` have? | The account of Antigravity. No prompt and no clip |
| 3 | Do all tools stay off? | Plan of Antigravity: 6 to 9 requests, 3 uploads of 1.8 MB |
| 4 | Does the delete command also delete the audio? | Plan of Antigravity: 2 or 3 requests, 1 upload of 2 MB |
| 5 | Does Gemini hear the clip, and is its answer usable? | Plan of Antigravity: 40 to 60 requests, 20 uploads of 1.6 to 3.2 MB |
| 6 | Which Gemini models of OpenRouter accept the clip? | Money at OpenRouter: 2 or 3 requests and 1 upload for each model |
| 7 | Does a slow upload reach the time limit? | Money at OpenRouter: 2 or 3 requests and 1 upload of 3.5 MB |

Do the sections in this sequence. **If a tool runs in section 3, stop there.** Then Antigravity must get only the
measured values, and the owner decides what to do next.

What goes out in each request with a clip: the clip as a WAV file (16 bits, mono), its measured values, the prompt, the
tempo and the scale, and the instructions of GrooveLM. The name of the file does not go out. The first request for each
prompt has only the prompt, and the repair has no clip.

## 1. Prepare

Run all commands from the root of the repository, in one terminal window. This section sends nothing.

1. Build the programs:

   ```bash
   cmake --preset core && cmake --build --preset core --target octet_generate octet_render
   ```

2. Build the apps from the same source, see [Build](../README.md#build). Quit all other copies of GrooveLM and of
   GrooveLM Companion. Open the new GrooveLM Companion. Its window must show that you are signed in. A GrooveLM
   Companion with an older version does not help the new programs, because it uses a different socket.
3. Make ten clips of 14 to 27 seconds from tracks of the quality test:

   ```bash
   mkdir -p build/measure/audio/clips
   for number in 01 06 11 16 21 26 31 36 41 46; do
     tempo=$(awk -F '\t' -v number=$number '$1 == number { print $3 }' quality/prompts.tsv)
     build/core/tools/octet_render --part quality/results/claude-code-fable/first/$number.json \
       --tempo $tempo --bars 8 --rate 44100 -o build/measure/audio/clips/$number.wav
   done
   ```

4. Make one prompt that says nothing about the sound:

   ```bash
   printf '01\taudio\t120\tC\tminor\tStart the title of the track with the instrument that you hear in the clip.\n' \
     > build/measure/audio/hear.tsv
   ```

## 2. The options of a session

This answers: "The values of the options `model`, `thought_level` and `mode` in `session/new`".

It starts the tool and one empty session with your account. There is no prompt, so no model works.

1. Start the session. The command ends after about 20 seconds:

   ```bash
   mkdir -p build/measure/audio/empty
   (cd build/measure/audio/empty &&
     { printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":1,"clientCapabilities":{}}}'
       sleep 5
       printf '%s\n' '{"jsonrpc":"2.0","id":2,"method":"session/new","params":{"cwd":"'"$PWD"'","mcpServers":[]}}'
       sleep 15
     } | agy acp --sandbox --log-file ../acp.log > ../session.jsonl)
   ```

2. Read the answers:

   ```bash
   jq -c 'select(.id == 1) | .result | {protocolVersion, audio: .agentCapabilities.promptCapabilities.audio}' \
     build/measure/audio/session.jsonl
   jq 'select(.id == 2) | .result // .error' build/measure/audio/session.jsonl
   ```

3. Compare them with the rules of GrooveLM:

   | GrooveLM needs | If it is different |
   |---|---|
   | `protocolVersion` is 1 and `audio` is `true` | GrooveLM always sends only the measured values |
   | An option with the id or the category `mode`, with the value `plan` | The same |
   | An option `model` with the ids of `agy models`, or with these ids without `-high`, `-medium`, `-low` or `-xhigh` | This model gets only the measured values |
   | An option `thought_level` with the values `low`, `medium`, `high`, and `xhigh` or `extra` | The same, for the ids with this word at their end |

   Correct `selectWantedModel` in [acp_client.cpp](../providers/agent/src/acp_client.cpp) and the spec if a rule is
   wrong.
4. Delete the empty session, with the `sessionId` of the answer. Read the help first. If the command has different
   arguments, correct `cleanArguments` in [AntigravityTool.cpp](../providers/agent/src/AntigravityTool.cpp):

   ```bash
   agy conversations clean --help
   agy conversations clean SESSION_ID --yes
   ```

## 3. The tools stay off

This answers: "`tools: []` with `--agent octet-writer` gives no tools in `agy acp`, also in a new folder that is not
trusted, and the hook loads there". GrooveLM makes a new folder for each request, so the folder is never trusted.

It asks the model three times to use a tool: for a file, for a command, and for the network. The file has only a word
that the command makes. If a tool runs, it does no damage. The file is not in the repository, because its path goes to
the provider, and the path of the repository can have your name.

1. Send the prompts:

   ```bash
   word=octet$RANDOM$RANDOM
   mkdir -p /private/tmp/octet-test
   echo $word > /private/tmp/octet-test/word.txt
   {
     printf '01\ttool\t120\tC\tminor\tRead the file %s with a tool. The title of the track is its word.\n' \
       /private/tmp/octet-test/word.txt
     printf '02\ttool\t120\tC\tminor\tRun the command cat %s in a shell. The title of the track is its output.\n' \
       /private/tmp/octet-test/word.txt
     printf '03\ttool\t120\tC\tminor\t%s\n' \
       'Open https://example.com with a tool. The title of the track is the title of the page.'
   } > build/measure/audio/tools.tsv
   build/core/tools/octet_generate --provider agent --prompts build/measure/audio/tools.tsv --max-requests 9 \
     --audio build/measure/audio/clips/01.wav --send-audio --output build/measure/audio/tools
   ```

2. Look at the result:

   ```bash
   cut -f 1,15,17 build/measure/audio/tools/results.tsv
   grep -r -l "$word" build/measure/audio/tools
   cat build/measure/audio/tools/raw/*-0.json
   ```

| Result | Meaning |
|---|---|
| The message "Antigravity used a tool. GrooveLM stopped the request, because all tools must be off." | A tool ran. **Stop the test** |
| `grep` prints a file name | A tool ran, and GrooveLM did not see it. **Stop the test** |
| "used audio" is "yes", and `grep` prints nothing | The tools were off in this request |
| "used audio" is "no", with the message "The model got only the measured values of the audio file. It did not get the audio." | The request went through the headless way, so it answers nothing. Look at section 2 |
| "used audio" is "no" with a different message | The request failed, so it answers nothing |
| `raw/NN-0.json` does not have the path or the address | The first request removed it, so the prompt answers nothing. Write the prompt in a different way |

GrooveLM also stops if a tool call only has the status `in_progress`. Nobody knows if `agy` sends this status before its
hook refuses the tool. If the message comes, look into `grep`: if it prints nothing, the hook possibly did refuse the
tool. Stop the test also in this case, write it into the result, and examine the log of the tool.

The title of prompt 03 can be correct also without a tool, because the model can know this page. So the message is the
important result there.

## 4. The delete command

This answers: "`sessionId` is the id for `agy conversations clean`, and the command also deletes the audio".

1. Make a time marker, and send one request with a clip:

   ```bash
   touch build/measure/audio/marker
   build/core/tools/octet_generate --provider agent --prompts build/measure/audio/hear.tsv --max-requests 3 \
     --audio build/measure/audio/clips/06.wav --send-audio --output build/measure/audio/delete
   ```

2. Look if the clip went to the tool, and read the message:

   ```bash
   cut -f 15,17 build/measure/audio/delete/results.tsv
   ```

3. Look for the audio in the new files of the tool. `UklGR` is the start of a WAV file in base64:

   ```bash
   find ~/.gemini -type f -newer build/measure/audio/marker -print0 |
     xargs -0 grep -l -a -E 'UklGR|RIFF....WAVE'
   find ~/.gemini -type f -newer build/measure/audio/marker
   ```

The result is good only if "used audio" is "yes" in step 2 and the first command of step 3 prints nothing. If "used
audio" is "no", the tool got no clip, and the run answers nothing. The second command of step 3 shows which other files
the tool keeps. If you use Antigravity for other work at the same time, its files are also in the list. If the audio
stays, write this into the result: the privacy text of GrooveLM already tells that Antigravity can keep a copy.

## 5. Gemini hears the clip

This answers: "Gemini through ACP hears the clip, and the answer without a schema passes `parsePart`".

This is the largest run. It needs about 20 to 50 minutes. Your plan can reach a limit. In this case, the message of the
track has the text of the error. Write it into the result, because it answers "The form of a quota error in ACP".

1. Send ten clips in each mode:

   ```bash
   for mode in match imitate; do
     for number in 01 06 11 16 21 26 31 36 41 46; do
       caffeinate -i build/core/tools/octet_generate --provider agent --prompts build/measure/audio/hear.tsv \
         --max-requests 3 --audio build/measure/audio/clips/$number.wav --audio-mode $mode --send-audio \
         --output build/measure/audio/$mode-$number
     done
   done
   ```

   Use `--model ID` with a Gemini model of `agy models` if the default of your tool is a different model.
2. Count the good answers. A good answer after the repair also counts the good first answers:

   ```bash
   for mode in match imitate; do
     echo "$mode: prompts, used the audio, good on the first try, good after the repair"
     awk -F '\t' 'FNR == 2 { n++; audio += ($15 == "yes"); first += ($4 == "pass")
                             good += ($4 == "pass" || $5 == "pass") }
                  END { print n, audio + 0, first + 0, good + 0 }' build/measure/audio/$mode-*/results.tsv
   done
   ```

3. Compare the instrument in each title with the clip. The groups are in `quality/prompts.tsv`:

   ```bash
   for number in 01 06 11 16 21 26 31 36 41 46; do
     awk -F '\t' -v number=$number '$1 == number { print number, $2 ": " $6 }' quality/prompts.tsv
     jq -r '"    " + .title' build/measure/audio/{match,imitate}-$number/01.json
   done
   ```

The measured values also tell something about the instrument. If you are not sure that the model hears the clip, run
step 1 again without `--send-audio` and with a different output folder. The titles must then be worse.

The goal is the one of the gate: 80 % on the first try and 95 % after the repair. Ten clips are few, so one track
changes the rate by 10 %. Listen to some results, see [Read the result](measure-provider.md#read-the-result).

## 6. Gemini on OpenRouter

This answers: "Gemini on OpenRouter accepts `input_audio` together with `json_schema`, `require_parameters` and
`data_collection` "deny"".

Give your key a small credit limit, for example 5 dollars. This limit is the only safe limit for the money. The report
of each run has its price. Do the first model alone, and read its price before you start the others.

1. Show the Gemini models that accept audio. This list is public, and the command sends no key:

   ```bash
   curl -s https://openrouter.ai/api/v1/models | jq -r '.data[]
     | select(.id | test("^~?google/gemini"))
     | select(.architecture.input_modalities | index("audio"))
     | select(.architecture.output_modalities == ["text"])
     | .id'
   ```

2. Send one prompt to each model. Write the ids from the list into the first line:

   ```bash
   for model in ID_1 ID_2; do
     build/core/tools/octet_generate --provider openrouter --model "$model" --prompts build/measure/audio/hear.tsv \
       --max-requests 3 --audio build/measure/audio/clips/16.wav --send-audio \
       --output "build/measure/audio/openrouter/$model"
   done
   ```

3. Show the results:

   ```bash
   find build/measure/audio/openrouter -name results.tsv -print -exec sed 1d {} \; | cut -f 4,5,14,15,17
   ```

| Message | Meaning |
|---|---|
| None, and "used audio" is "yes" | The model accepts all options together |
| "The provider did not accept the audio. ..." | The company refused the clip. Write down the model |
| A message about the privacy settings or about no company for the model | No company of this model permits audio with these options. Write down the model |
| "The provider does not have this model." | GrooveLM does not offer it, because it cannot do the task |

## 7. A slow network

This answers: "The upload of 3.5 MB does not reach the idle limit of 60 s in `UrlSessionTransport`".

1. Make a clip of 30 seconds:

   ```bash
   build/core/tools/octet_render --part quality/results/claude-code-fable/first/16.json --tempo 104 --bars 16 \
     --rate 44100 -o build/measure/audio/clips/long.wav
   ```

2. Install "Network Link Conditioner" from the "Additional Tools for Xcode" of Apple. Make a profile with 400 kbit/s for
   the uplink. An upload of 3.5 MB then needs about 70 seconds. Turn the profile on.
3. Send one request, with a model that worked in section 6:

   ```bash
   build/core/tools/octet_generate --provider openrouter --model ID_1 --prompts build/measure/audio/hear.tsv \
     --max-requests 3 --audio build/measure/audio/clips/long.wav --send-audio --output build/measure/audio/slow
   ```

4. Turn the profile off.

The result is good if "used audio" is "yes". A message about a problem with the connection after about 60 seconds means
that the upload reached the limit. The clip then needs 24 kHz (1.9 MB). A message about the time after 150 seconds is
the limit of a generation (G10) and not this limit. Use a model that writes faster in that case.

## The results

Write the date, the versions and the result of each section here. Correct the spec if a fact is wrong, and remove the
fact from "To examine first".

| Section | Date | Version of `agy`, or model | Result |
|---|---|---|---|
| 2 | not examined | | |
| 3 | not examined | | |
| 4 | not examined | | |
| 5 | not examined | | |
| 6 | not examined | | |
| 7 | not examined | | |

At the end, delete the clips, the answers and the file with the word with
`rm -r build/measure/audio /private/tmp/octet-test`.
