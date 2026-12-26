# GrooveLM

GrooveLM gives musicians a language model that works like a studio partner. It starts a sound, you shape it with your
hands, and you learn how it works.

[Read the mission](docs/mission.md)

<p align="center"><img src="docs/images/splash.png" width="600" alt="GrooveLM. The model starts. You take over."></p>

## What GrooveLM is not

- It is not a generator for finished songs.
- It does not make audio with a neural network. A synthesis engine plays each note live.
- It does not replace the musician.

## State of the project

GrooveLM is a standalone app, a VST3 plugin and an Audio Unit plugin for macOS. There is no release yet. The earlier
name of the project was "octet", and the code still uses it for internal names.

You can do this today:

- Generate a track from a prompt, with the notes, the sound and 16 knobs on four pages.
- Change the current sound with a prompt, for example "darker".
- Change each step in a step sequencer in the style of the Elektron machines.
- Use sounds that contain modules from the open source code of Mutable Instruments, Airwindows and Ghost Note Audio.
- Add an audio file to the prompt.
- Match the harmony of the other tracks.
- Go back to an earlier version, and lock a knob.
- Read an explanation of the sound design and the composition of a track.
- Load a factory preset, save your own presets, and record full bars to a WAV file.

This comes next:

- Tests of the 16 knobs, the sound modules, the audio files and the explanations with real models. Automatic tests cover
  these features, but no request with them went from GrooveLM to a real model yet.
- A signed release with an installer.

[Planned features](docs/features.md) has the details. [Status of the requirements](docs/status.md) shows what is tested.

## Models

GrooveLM asks for a provider when you open it the first time. Nothing goes to a provider before you select one.

| Provider | What you need |
|---|---|
| Claude API (recommended) | A key from the [Claude Console](https://platform.claude.com) |
| OpenRouter | A key from [OpenRouter](https://openrouter.ai) |
| Antigravity (experimental) | The installed command line tool `agy`. In a DAW, the GrooveLM app must also be open, with Antigravity selected |

GrooveLM sends your prompts, the code, the knobs and the notes of the tracks, and facts about the session to the
provider. If you add an audio file, it sends measured values of it. It sends the audio only after you permit it, and
only to a model that accepts audio. The keys are in the keychain of macOS. Without a provider, you can play the example
tracks, load a preset, or paste a track as JSON.

With "Adapt current sound", the model changes the sound that plays now, for example with the prompt "darker". With "Keep
composition", the notes stay the same.

With "Add audio", you load an audio file for the prompt of a track. "Match" writes a part that fits with the file.
"Imitate" comes as near to the file as the model can. GrooveLM uses 30 seconds of the file at most. Drag on the waveform
to select the start. A line below it always tells which data goes to whom. Use only audio that you made or that you have
the right to use.

The register "Explanation" in the side panel names the sound modules of the track. Click "Explain sound design and
composition", and the model explains how the sound is made and why the composition works. The register "Code" has the
code. Each version keeps its explanation in the session.

The Session menu of the standalone app has the entry "Debug panel" (Shift+Command+D). It shows the last 50 requests to
the model with their complete texts and answers. They stay in memory until you quit, and never go to the disk.

## Knob pages

Each new sound has 16 knobs on four pages: Texture, Shape, Effects and Filter. Select a page on the pad or in the side
panel, or press the keys 1 to 4. Sounds from an older version of GrooveLM keep their four knobs and sound the same. If
you generate or adapt such a sound, the new version has the four pages.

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
any session. The standalone app and the plugins use the same folder: `~/Library/Application Support/GrooveLM/Presets`.
The same menu has the factory library, with 18 presets that are part of the program.

Sessions are files with the ending `.groovelm`, and presets have the ending `.groovelmpreset`. GrooveLM also opens files
with the earlier endings `.octet` and `.octetpreset`.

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

The preset `dev` makes the app `build/dev/app/Octet_artefacts/RelWithDebInfo/Standalone/GrooveLM.app`.

The build does not install the plugins. To copy them to your user plug-in folders, configure with
`-DOCTET_INSTALL_PLUGINS=ON`.

## Render without the app

```bash
build/dev/tools/octet_render examples/default.groovelm -o loop.wav --stems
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
build/dev/app/Octet_artefacts/RelWithDebInfo/Standalone/GrooveLM.app/Contents/MacOS/GrooveLM --self-test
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
LGPL-2.1-or-later. The sound modules use code by Emilie Gillet, Chris Johnson and Ghost Note Audio
under the [MIT licence](docs/licenses/modules.txt).

GrooveLM is an independent project. It has no connection with Elektron, Mutable Instruments, Airwindows or
Ghost Note Audio.
