# claude-code-fable

- Tool and version: Claude Code in the Claude Agent SDK, version not known
- Model, exact name: Fable 5.2 (claude-fable-5-2)
- Reasoning setting, or "not known": not known
- Other agents or subagents used: no
- Time for the first answers: approximately 7 minutes to write the files (13:06:41 to 13:13:35). I planned the tracks before I wrote down the start time, so the full time is longer and not known.
- Time for the repairs: less than 1 minute
- First attempt: 49 of 50 passed
- After one repair: 50 of 50 passed

## Reasons for the failures
- A limit of `rspline` was above 1000 (1800 and 5200 for a cutoff in Hz): 28

## Rules that I broke
- None of the six rules.
- A deviation from section 3: I wrote down the start time after I planned the tracks, not immediately after I read the reference text.
- The folder `src/` contains the Python files that wrote my text into the JSON files. The script expands my chord notation (`60+63+67`, with an optional strum step) into single notes. It adds no other content.

## Problems with the reference text
- The text says "The engine keeps risky arguments in a safe range ... from -1000 to 1000". This reads as if the engine limits the value. But the checker rejects a plain number outside this range. The text must say "rejects".
- The entries of `randomh` and `randomi` give the limit of 1000. The entries of `rspline`, `jspline` and `random` do not. Add it there, and add an example for a cutoff: `kf rspline 0.18, 0.52, 0.1, 0.6` and then `kf * 10000`.
- The output level of `mode` is not given. It increases with the frequency, so it is difficult to balance low drums with high bells.
- The number of samples in one control period is given only indirectly ("each 32 samples"). A decay that is calculated for each control period needs this number.
- It is not clear if the phase of `phasor`, `lfo` and `lpshold` in "fx" always starts at beat 0 of the loop. A gate rhythm or a sweep of four bars needs this.
- The text does not say if `mpulse` with the interval 0 gives one single click.
