# claude-code-haiku

- Tool and version: Claude Code (CLI), version not known
- Model, exact name: claude-haiku-5-5
- Reasoning setting, or "not known": not known
- Other agents or subagents used: no
- Time for the first answers: 12:53 to 13:00 (about 7 minutes, local time, 25 Dec 2026)
- Time for the repairs: 13:00 to 13:02 (repair files written, then measured again at 13:02)
- First attempt: 42 of 50 passed
- After one repair: 49 of 50 passed

## Reasons for the failures
- Track 12: no assignment of aL and aR in the voice (silent output).
- Track 23: name "o1" is not a valid variable name.
- Tracks 32 and 33: a knob was used as the argument of the wrong opcode (the value was outside its range), so the output was too quiet.
- Tracks 34, 42, 46, 50: a knob did not change the sound clearly enough between its minimum and maximum (Breath and Tone in 34, Air in 42, Room in 46, Glitch in 50).
- Track 34 failed again after the one repair: the Breath knob still has no audible difference.

## Rules that I broke
None

## Problems with the reference text
- A knob value outside the range of its opcode argument gives silence or "too quiet". The checker does not name the knob. Say that each knob range must fit the argument it sets.
- The checker rejects a knob that changes the sound only a little, for example a noise layer at level 0.3. The text does not give a level change that counts as "clear".
- The text does not list the mode names that the checker accepts. I used blues, harmonic minor, lydian, mixolydian, dorian, phrygian, major pentatonic and minor pentatonic. All passed the scale check.
- "pitched" is not defined for tuned percussion, such as bells and marimba. I set it to true for those tracks.
- "The first time of an envelope must be above 0" is not clear. The examples use 0 as the start value (ia). Say which value must be above 0.
- A room knob on a single long note with a low maximum (0.5) did not pass. The text says to make the maximum loud, but it does not give a number.
