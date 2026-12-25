# Octet

Octet is an instrument rack for macOS. An AI model writes each track from a text prompt: the notes, the sound, and four
knobs that change the sound. Octet is a VST3 plugin, an Audio Unit plugin and a standalone app. Csound is the first
sound backend. "Octet" is a working title.

This repository contains phase 1: the core, the Csound backend and the plugin shell. It has no model connection yet.
You can play the example tracks, or paste a track as JSON. See [docs/status.md](docs/status.md) for the state of each
requirement.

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

The build does not install the plugins. To copy them to your user plug-in folders, configure with
`-DOCTET_INSTALL_PLUGINS=ON`.

## Render without the app

```bash
build/dev/tools/octet_render examples/default.octet -o loop.wav --stems
```

`octet_render --check part.json` checks one track in the JSON format and prints the result.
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

- [Architecture](docs/architecture.md)
- [Status of the requirements](docs/status.md)
- [Generation quality test](quality/README.md): a task for AI agents that write 50 tracks
- [ADR 0001: one Csound instance for each track version](docs/adr/0001-one-csound-instance-per-version.md)

## Licence

Octet is licensed under AGPL-3.0-only. See [LICENSE](LICENSE). It uses JUCE under AGPLv3 and Csound under
LGPL-2.1-or-later.
