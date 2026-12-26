# F12: Explain sound design and composition

The [common rules](README.md) apply.

## Goal

The user understands how a sound is made and why the composition works, without reading code.

## Behaviour

### The two registers

The code view in the side panel becomes two registers: `Explanation` first, then `Code`. The selected register stays for
all tracks until the program ends. The first one is `Explanation`. "Copy" copies the text of the open register.

### The explanation

| State | Text in the register | Button |
|---|---|---|
| No track or no sound | `This track has no sound yet.` | Disabled |
| GrooveLM cannot play the version, for example because its backend is not there | `GrooveLM cannot play this version, so the model cannot explain it.` A saved explanation stays below it | Disabled |
| No explanation | `The model can explain how this sound is made and why the composition works.` | `Explain sound design and composition` |
| No model | The same | `Connect a model`, which opens the model settings |
| The model works | `The model writes the explanation. The track continues to play.` | `Cancel` |
| Explanation | The line with the modules, then `Sound design` and `Composition` with their texts | `Explain again` |
| Explanation, and the user changed the track after it | Before the text: `You changed the track after this explanation.` | `Explain again` |
| Failure | The reason. An old explanation stays below it | `Try again` |

- GrooveLM asks the model only after a click, with the selected model.
- The request explains the version that plays at the click. It can run together with a generation, also of the same
  track. The result goes to its version, also if the user selected a different version.
- Each version has its own explanation, and the session contains it. A duplicate of a track has a copy. A new version
  starts without one. A preset and a copied track do not contain it.
- "Changed" means a change by the user of a knob, a note or a step of this version, also during the request. Automation
  of the host does not count, and also not the lock of a knob, because the sound stays the same.
- The time limit is 150 seconds, as in G10.
- The text is always English and has about 200 words.

### The modules

GrooveLM finds the sound modules in the code (F8, F10) and writes them in the first line, so the model cannot invent
one:

- `Modules: Plaits, Clouds (open source code by Mutable Instruments).`
- `Modules: Plaits (open source code by Mutable Instruments), Galactic (Airwindows).`
- `Modules: none. The sound is written directly in Csound.`

The line comes from the present code and not from the saved explanation. It also shows before the first explanation.

## The request

The system text is always the same. It tells:

- Write for a musician who does not read code. Use short, simple sentences.
- `soundDesign`: the source of the sound, the module and its role, the filter, the envelopes and the effects, in the
  order of the signal. Then name two or three knobs with their labels, and tell what the user hears when they move.
- `composition`: the rhythm, the choice of the notes, the scale, and how the part fits with the other tracks. Tell why
  it works, and do not only list the notes.
- Use only facts from the request. Name only the modules in the list. Do not write code, variable names or note numbers.
- Do not name artists, songs or bands (G2).

The user text has the tempo, the scale, the length, the title and the prompt of the version, the code, the knobs with
their labels and present values, the notes as they play, the step settings in words, the modules with their role, and
the other tracks as in F2. "Match harmony" does not matter here, because the text explains and does not write.

The answer is a JSON object with the two texts `soundDesign` and `composition`. GrooveLM refuses an empty text and cuts
a text after 4000 characters. There is no second try. For an imported version, the title, the prompt and the comments of
the code do not go to the model (G2).

## Decisions

| Decision | Source |
|---|---|
| Two registers, with the explanation first | owner |
| Only after a click, with the selected model, with Cancel | owner |
| About 200 words, sound design first, then composition | owner |
| The original names of the modules, found by GrooveLM | owner |
| One explanation for each version, saved, with a mark after a change | owner |
| Examples, presets and pasted tracks also work | owner |
| The mark is a stored flag. Reason: automation must not set it | spec |
| The names of the modules go to the model only in this request. The writing request stays without them (F9) | spec |
| The answer is plain text. GrooveLM removes Markdown signs at the start of a line | spec |
| If a different version plays than the one that the model explains, the text has its number, for example "The model writes the explanation of version 2." | spec |
| The button is above the text. Reason: it then shows in the default window without scrolling | spec |
| Without a model, the button is always "Connect a model". An old explanation stays | spec |
| The instance of GrooveLM knows the selected register, as it does for the step sequencer. So the register also stays when the user closes the window | spec |

## Design

- `TrackVersion::explanation` is optional: `soundDesign`, `composition`, `model` and `isOutdated`. The session codec
  writes it as an optional member. The format version stays 3, and an older GrooveLM ignores it.
- `Backend::modules(const TrackCode&)` gives the modules in the order of the code: the word in the code, the name of the
  original, its author and its role in some words. The table is in `backends/csound/src/ModuleOrigins.cpp`. A test
  compares it with the opcode table, so a new module cannot be forgotten.
- `ExplanationPrompt.h` in `core` has pure functions for the system text, the request, the schema and the parser.
- `SessionController::explain(id)` and `cancelExplanation(id)`. `TrackStatus` gets `isExplaining` and
  `explanationProblem`. The phase of the track does not change. `waitingForModel()` counts the request.
- The explained version cannot leave the list while the request runs, as for the source of an adaptation.
- The result increases `versionChanges()`, so the host stores the project.
- In the debug panel (F13), the step is `Explain`.

## Tests

- The request for each example, for a part without modules, for an imported part and for a part with step settings.
- The parser: a good answer, an empty text, a missing member, no JSON, Markdown, a very long text, bad UTF-8.
- The controller: result, error, cancel, time limit, provider removed, version changed, edit during the request, a
  generation at the same time, track removed, session closed.
- The codec: with and without an explanation, wrong types, an old session.
- The interface: all states of the table, the register, Copy, the keyboard, the names for a screen reader, the three
  window sizes with `octet_ui_snapshot`.

No request goes to a real model in the tests. The owner starts the first real one.
