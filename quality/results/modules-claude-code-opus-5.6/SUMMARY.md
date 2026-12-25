# modules-claude-code-opus-5.6

This is the first test of the [sound modules](../../../docs/specs/F8-sound-modules.md) with the 50 prompts of
[prompts-modules.tsv](../../prompts-modules.tsv).

- Tool and version: Claude Code, version not known
- Model, exact name: Opus 5.6 (claude-opus-5-6)
- Reasoning setting, or "not known": not known
- Other agents or subagents used: yes. Eight agents wrote the tracks. Each agent got the reference text and its own
  prompts
- Time for the first answers: not measured
- Time for the repairs: no repair was necessary
- First attempt: 50 of 50 passed
- After one repair: 50 of 50 passed

## Use of the modules

[modules.tsv](modules.tsv) has the modules of each track. `quality/count-modules.py` makes it.

| Value | Tracks |
|---|---|
| Uses a module | 45 of 50 |
| Uses a module as the source of the sound | 41 |
| Uses a module in the effect | 37 |
| Uses no module | 5: 108, 118, 124, 130, 148 |

## Ratings of the owner

[ratings.tsv](ratings.tsv) has the ratings. The owner rated 49 tracks, all except 144.

| Points | Tracks |
|---|---|
| 5 | 101, 102, 104, 122, 125 |
| 4 | 103, 105, 111, 114, 116, 129, 136, 142, 143, 145, 146, 149, 150 |
| 3 | 22 tracks |
| 2 | 108, 115, 118, 119, 124, 127, 130, 134, 148 |

- The average is 3.3 points.
- All 18 tracks with 4 or 5 points use a module. The five tracks without a module got 2 points each, and the tracks with
  a module got 3.4 points on average. This is not a proof: the prompts are different, and the owner did not hear the same
  prompt with and without the modules.
- Agents also rated the tracks. They cannot hear, so they used measurements and pictures. Their points have no relation
  to the points of the owner: the correlation is between -0.1 and 0. Do not use such agents in place of a listener.
- The 18 best tracks are the [factory library](../../../app/factory).

## Clicks in tracks 109 and 137

The owner heard artefacts. The cause is the vinyl crackle that the model wrote, and most probably not the engine. Both
tracks have single, loud clicks from `dust2` over a dark sound without noise. Without this line, the peaks
above 6 kHz are 36 dB and 46 dB lower, and the spectrogram shows no other click. The owner has not confirmed this yet. The reference text now tells the model to put
soft noise under a crackle and to make it quieter.

## Rules that I broke

- The agents wrote no bars and no scale. A script added them from the rows and then made the checksums again.
- Names of artists were replaced in the prompts before the agents got them, as Octet does it.
- Several modules and the reference text changed after the answers, because of the faults that this test and a review
  found. The owner rated the tracks with the old modules. A new measurement with the corrected modules gives the same pass
  rate. A new proof needs new prompts.

## Problems with the reference text

These statements were missing or not clear. The text now has them: the level of hats against a kick, a loud reverb for
large rooms, the time of `mpulse`, one chord number for each note, the arpeggio of `syn_chip` with one note, and the rules
for a crackle.
