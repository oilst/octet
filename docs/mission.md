# Mission

**GrooveLM gives musicians a language model that works like a studio partner. It starts a sound, you shape it with your
hands, and you learn how it works.**

## Why this project exists

I am a programmer and a researcher in medical AI. I am also a musician. For more than 20 years, I have played live and
produced tracks with modular synthesizers and drum machines. I also organize an open jam night in my city.

AI music generation fascinates me, but I cannot use it in my music. To me, the result does not sound good yet. I get a
finished audio file, and I have no control over it. That is no fun.

I think that the reason is the controller. Language is a good way to ask for an idea. It is a bad way to shape a sound.
No sentence replaces a hand on a filter knob.

But I know a different side of language models. When I write code or do research, a model is a good partner. It gives me
ideas, it knows a lot, and it answers when I ask why. I want the same partner for sound design and composition.

## What GrooveLM does

You ask for one element, for example a bass line. The model writes the notes and the sound, and it gives you knobs that
fit this sound. From there, it is your instrument. You turn the knobs, change the steps and combine the tracks.

## Principles

These principles decide which features GrooveLM gets.

1. **Words start a sound. Hands shape it.** After the first prompt, you can continue without words.
2. **Elements, not songs.** The model writes one track at a time. You make the music from the tracks.
3. **Nothing is hidden.** A track is code, notes and knobs, not a finished audio file. You can read all of it.
4. **You learn from each sound.** The model tells you how it made the sound, and why the notes fit with the bass.
5. **You decide.** The model does not change a track unless you ask. You can go back to an earlier version, and a locked
   knob keeps its value.
6. **It must be fun.** GrooveLM is an instrument. It must feel good on a jam night, not only in a studio.

Principle 4 is built: the model can explain each sound and its notes (F12). No request for an explanation went to a real
model yet, so nobody knows how good the explanations are.

## What GrooveLM is not

- It is not a generator for finished songs.
- It does not make audio with a neural network. A synthesis engine plays each note live.
- It does not replace the musician.

## Where the ideas come from

- **Elektron:** the sequencer and the modulation follow the ideas of the Elektron machines: steps, conditions,
  retrigs, a different length for each track, and knob values for one step.
- **Mutable Instruments:** the sound modules use the open source code of Plaits, Elements, Rings, Clouds, Beads and
  Warps.
- **Airwindows and Ghost Note Audio:** the tape, the mixer drive and three long reverbs use their open source code.
- **Csound:** the first sound engine. It can build almost each type of synthesis from text, so a model can write for it.

GrooveLM is an independent project. It has no connection with Elektron, Mutable Instruments, Airwindows or
Ghost Note Audio.

## The name

"Groove" is the goal. "LM" is the language model. It is also a greeting to the Linn LM-1, a drum computer from 1980.

The icon shows the same idea. The ring is a pattern of 16 steps. The knob points at the orange step: the model writes the
pattern, and you change it.
