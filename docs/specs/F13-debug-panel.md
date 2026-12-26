# F13: Debug panel

The [common rules](README.md) apply.

## Goal

The user can read each complete request to the model and each complete answer.

## Behaviour

- The Session menu of the standalone app has the entry "Debug panel" with a tick while the panel is open. The same entry
  is in the menu bar. The shortcut is Shift+Command+D.
- The panel is a separate window, 900 x 640 at first and 560 x 360 at least. It stays open next to the main window.
  GrooveLM remembers its size and its place, but it does not open the window at the start.
- A plugin has no debug panel, because it has no menu for it.

### The list

Left is a list with the newest request at the top:

| Part | Example |
|---|---|
| Time | `14:30:05` |
| Track | `Track 2` |
| Step | `Names`, `Write`, `Repair` or `Explain` |
| Model | `Claude Opus 5.6` or the id |
| Duration | `12.4 s`, and it counts while the request runs |
| Result | `Working`, `Answer`, `Error` or `Cancelled`, with a colour and always with the word |

### The details

Right are the details of the selected request, with these registers:

| Register | Content |
|---|---|
| `Prompt` | The text for this request. This register is open first |
| `Instructions` | The system text |
| `Format` | The JSON Schema of the answer |
| `Answer` | The raw answer. A JSON answer is indented. If it is not JSON, or if it is very long, the text stays as it is |
| `Error` | The error for the user, or "No error" |

- Above the registers is one line with the provider, the model, the length of the instructions, the prompt and the
  answer in characters, and the length of the audio clip in seconds if the request has one.
- "Copy" copies the text of the open register. "Copy all" copies the complete request and its answer as Markdown.
- "Clear" empties the list. Requests that work stay.
- A new request does not change the selection. If the newest request is selected, the selection follows the newest one.
- The list has the keyboard focus when the window opens, and a frame shows it (U6).
- The user can select text, use the arrow keys in the list and Command+F to find a text in the open register.

### Privacy

- GrooveLM keeps the last 50 requests in memory, also while the panel is closed. It never writes them to the disk.
- The list never contains a key. It never contains the samples of an audio clip.
- The empty panel tells: `GrooveLM shows the next requests to the model here. It keeps the last 50 requests until you
  quit.`

## Decisions

| Decision | Source |
|---|---|
| A separate window, only in the standalone app | owner |
| All requests with the complete texts, with Copy and Clear | owner |
| The last 50 requests, also from before the panel opened. Nothing goes to the disk | owner |
| The panel shows the request as GrooveLM gives it to the provider. A provider adds its own frame, for example the schema in the text for Antigravity | spec |
| 32 MB at most for all texts together. The oldest requests go first | spec |
| The panel shows 300,000 characters of a text at most, and a line tells it. Copy gives the complete text. Reason: a longer text stops the interface for some seconds | spec |
| The shortcut is Shift+Command+D. The first version of this spec had Option+Command+D, but macOS uses it to hide the Dock | spec |
| GrooveLM does not indent a JSON text that gets longer than 2 MB with its indents. Reason: a hostile answer can get 34 times longer, and this stops the interface | spec |

## Design

- `RequestLog` in `core` is a class with a lock. `begin()` gives a number, `finish()` adds the answer. `entries()` gives
  shared pointers to constant entries, so the interface copies no text. `revision()` tells about a change.
- `RequestThreads` writes to the log on its request thread. `SessionController::setRequestLog()` gives it, and null
  means no log. Only the standalone app gives one. The audio thread never uses it.
- An entry shares the system text and the schema with other entries that have the same text.
- `app/src/ui/DebugPanel.*` is the component, and `app/src/standalone/DebugWindow.*` is its window. The component gets a
  `RequestLog` and looks at `revision()` five times each second while it is visible.

## Tests

- Each step gives one entry with the correct step, the texts, the model and the duration. A cancelled request and an
  exception of a provider also end their entry.
- The log keeps 50 entries and 32 MB at most, also with many threads (run it with the thread sanitizer if possible).
- A request with a clip gives its length and no samples.
- The component: selection, registers, Copy, Copy all, Clear, a long prompt with 60,000 characters, no error for bad
  UTF-8.
- `octet_ui_snapshot` draws the empty panel, a panel with some requests and one with an error.
