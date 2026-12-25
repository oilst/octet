# claude-code-opus

- Tool and version: Claude Code (Claude Agent SDK), version not known
- Model, exact name: claude-opus-5-6
- Reasoning setting, or "not known": not known
- Other agents or subagents used: no. This run was itself one subagent of a workflow
- Time for the first answers: 7 min 34 s (12:57:00 to 13:04:34)
- Time for the repairs: less than 1 min after the first measurement
- First attempt: 35 of 50 passed
- After one repair: 50 of 50 passed

## Reasons for the failures
- `mpulse` with an interval of 100 s, but the checker permits 0.001 to 60: 01, 02, 03, 04, 05, 06, 07, 08, 09, 10, 11,
  16, 36, 37, 39. All 15 failures have this one cause. Each repair changes only this number to 50.

## Rules that I broke
None. Two facts for the comparison:
- I wrote the tracks in a short text notation, and a script wrote the JSON files. In this notation, one line of notes can
  apply to more than one bar. The script made no musical decisions.
- Before the first measurement, the script compared my notes with the scale and the limits of the README. I corrected
  7 tracks with it (13, 14, 16, 39, 41, 42, 50). It did not test Csound code.

## Problems with the reference text
- `mpulse`: the text does not give the range of `kinterval` (0.001 to 60). It also does not say how to make one single
  click for each note. This is the usual way to strike a `mode` resonator. A line such as "for one click: mpulse 1, 50"
  prevents all failures of this run.
- `mode`: the text does not give the level of the output. It also does not give the highest safe `xfreq` and `xq`.
- It is not clear if the first argument of a statement can start with a parenthesis, for example
  `asig butterlp (a1 + a2) * 0.5, 900`. Only `delayw` shows it. I did not use this form.
- `key.mode` in the README: the permitted words are not listed. The words of `prompts.tsv` are correct.
