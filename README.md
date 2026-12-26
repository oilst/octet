<p align="center"><img src="docs/images/splash.png" width="600" alt="GrooveLM. The model starts. You take over."></p>

# GrooveLM

**GrooveLM is a groovebox with a language model as your studio partner. The model starts a sound. You shape it with your
hands, and you learn how it works.**

It is a standalone app, a VST3 plugin and an Audio Unit plugin for macOS.

## Mission

AI can write a full song from one sentence. But you cannot turn a knob on it, and you do not learn anything from it.
Language is a good way to ask for an idea. It is a bad way to shape a sound.

GrooveLM uses the model in a different way: as the partner that you know from programming or research. You ask for one
element, such as a bass line. The model writes the notes, the sound and the knobs. Then you take over.

- **Words start a sound. Hands shape it.** Each sound has knobs that fit it.
- **Elements, not songs.** The model writes one track at a time. You make the music.
- **Nothing is hidden.** A track is code and notes, not a finished audio file. A synthesis engine plays it live.
- **You learn from each sound.** You can read how it is made.

I am a programmer and an AI researcher, and I have played modular synthesizers and drum machines for more than 20 years.
I build the studio partner that I want for my own music. [Read the full mission](docs/mission.md).

## State of the project

There is no release yet. GrooveLM is the new name of the project "Octet". The app, the files and the code still use the
earlier name.

| You can do this today | This comes next |
|---|---|
| Generate a track from a prompt, with the notes, the sound and four knobs | A step sequencer in the style of the Elektron machines |
| Change the current sound with a prompt, for example "darker" | 16 knobs for each sound, on four pages |
| Match the harmony of the other tracks | Sound modules from the open source code of Mutable Instruments |
| Go back to an earlier version, and lock a knob | An audio file as a part of the prompt |
| Save presets, and record full bars to a WAV file | Explanations of the sound and the harmony from the model |

[Planned features](docs/features.md) has the details, except for the explanations, which have no spec yet. [Status of the
requirements](docs/status.md) shows what is tested.

## Models

Octet asks for a provider when you open it the first time. Nothing goes to a provider before you select one.

| Provider | What you need |
|---|---|
| Claude API (recommended) | A key from the [Claude Console](https://platform.claude.com) |
| OpenRouter | A key from [OpenRouter](https://openrouter.ai) |
| Antigravity (experimental) | The installed command line tool `agy`. In a DAW, the Octet app or the app Octet Companion must also be open |

Octet sends your prompts, the code, the knobs and the notes of the tracks, and facts about the session to the provider.
If you add an audio file, it sends measured values of it. It sends the audio only after you permit it, and only to a
model that accepts audio. The keys are in the keychain of macOS. Without a provider, you can play the example tracks,
load a preset, or paste a track as JSON.

With "Adapt current sound", the model changes the sound that plays now, for example with the prompt "darker". With "Keep
composition", the notes stay the same.

With "Add audio", you load an audio file for the prompt of a track. "Match" writes a part that fits with the file.
"Imitate" comes as near to the file as the model can. Octet uses 30 seconds of the file at most. Drag on the waveform to
select the start. A line below it always tells which data goes to whom. Use only audio that you made or that you have
the right to use.

## Knob pages

Each new sound has 16 knobs on four pages: Texture, Shape, Effects and Filter. Select a page on the pad or in the side
panel, or press the keys 1 to 4. Sounds from an older version of Octet keep their four knobs and sound the same. If you
generate or adapt such a sound, the new version has the four pages.

## Step sequencer

The step sequencer below the pads shows the selected track. Click an empty step to add a note. Click a step to select
it, and click it again to mute it. Drag a step to move it. Command+C copies a step, and Command+V pastes it on a
different step, also in a different track.

The side panel then shows the page "Step". There you change the notes with a small keyboard or a drum list. You can also
shift the step, repeat it (retrig), and set a condition, for example a probability. A turn of a large knob changes the
sound only for this step.

Each track has its own length of 1 to 64 steps and repeats it by itself. Command+Z takes back a change. "Reset notes"
brings back the notes from the time before your first change.

## Presets

The button "Presets" of a track saves the sound, the notes, or both in a file. It also loads such a file into a track of
any session. The standalone app and the plugins use the same folder: `~/Library/Application Support/Octet/Presets`.
The same menu has the factory library, with 18 presets that are part of the program.

## Record

The standalone app has a record button. It writes full bars to a WAV file in your Downloads folder. You can select a
different folder in the Session menu.

## Build

You need macOS 12 or later, Xcode and CMake 3.28 or later. The first build downloads JUCE, Csound, Catch2 and
nlohmann/json at fixed commits. If Bison 3 is not installed, the build makes a private copy in the build folder.

```bash
cmake --preset dev
```

```bash
cmake --build --preset dev
```

```bash
ctest --preset dev
```

| Preset | Contents |
|---|---|
| `dev` | All targets for your processor |
| `core` | Core, Csound backend, tools and tests, without JUCE |
| `sanitize` | As `core`, with the address and undefined behaviour sanitizers |
| `release` | All targets as universal binaries (Apple silicon and Intel) |

The preset `dev` makes these two apps:

| App | Path |
|---|---|
| Octet | `build/dev/app/Octet_artefacts/RelWithDebInfo/Standalone/Octet.app` |
| Octet Companion, for an agent tool in a DAW | `build/dev/companion/OctetCompanion_artefacts/RelWithDebInfo/Octet Companion.app` |

The build does not install the plugins. To copy them to your user plug-in folders, configure with
`-DOCTET_INSTALL_PLUGINS=ON`.

## Render without the app

```bash
build/dev/tools/octet_render examples/default.octet -o loop.wav --stems
```

`octet_render --check part.json` checks one track in the JSON format and prints the result. With `--knobs 16`, it refuses
a track with four knobs, as the app does for the answer of a model.
`octet_render --part part.json -o part.wav` renders it. `octet_render --reference` prints the text that teaches a model to
write a track.

## Look at the interface without a host

This command writes pictures of the interface in three sizes to a folder:

```bash
build/dev/app/octet_ui_snapshot pictures
```

This command starts the standalone app, plays for some seconds, prints a result and quits:

```bash
build/dev/app/Octet_artefacts/RelWithDebInfo/Standalone/Octet.app/Contents/MacOS/Octet --self-test
```

## Documents

- [Mission](docs/mission.md)
- [Architecture](docs/architecture.md)
- [Status of the requirements](docs/status.md)
- [Planned features](docs/features.md)
- [Generation quality test](quality/README.md): a task for AI agents that write 50 tracks
- [Measurement of a model provider](quality/measure-provider.md)
- [ADR 0001: one Csound instance for each track version](docs/adr/0001-one-csound-instance-per-version.md)
- [ADR 0002: three ways to a model behind one interface](docs/adr/0002-ways-to-a-model.md)

## Licence

GrooveLM is licensed under AGPL-3.0-only. See [LICENSE](LICENSE). It uses JUCE under AGPLv3 and Csound under
LGPL-2.1-or-later. The sound modules use code by Emilie Gillet under the [MIT licence](docs/licenses/modules.txt).

GrooveLM is an independent project. It has no connection with Elektron or Mutable Instruments.
