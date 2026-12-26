# F11: Remove the companion app

The [common rules](README.md) apply.

## Goal

The app GrooveLM Companion goes away. The standalone app already starts the agent tool, so one app is sufficient.

## Behaviour

- The build makes no companion app.
- The standalone app keeps its server for the agent tool (M2). The server starts when the user selects Antigravity.
- A plugin must not start a program. In a DAW, a plugin can use Antigravity only while the GrooveLM app is open. The
  first-run screen, the model settings and each error message tell this. No text names a companion app.
- If the user quits the GrooveLM app during a request of a plugin, the plugin shows an error. The next request works
  when the app is open again.
- An older companion or an older app can still run. It does not disturb the new app, because the socket has a new name.

## Decisions

| Decision | Source |
|---|---|
| A plugin uses the server of the open GrooveLM app | owner |
| The word "companion" goes from all code and from all texts for the user | owner |
| The socket gets the name `agent-2.sock`. The protocol stays the same, with version 2 | spec |
| GrooveLM does not stop an old companion and does not delete its socket file. Reason: it can still serve an old plugin | spec |

## Design

| Now | New |
|---|---|
| `companion/` | Deleted, with its tests |
| `companion/src/StopSignals.*` | `app/src/standalone/StopSignals.*` |
| `CompanionServer` | `ToolServer` in `providers/agent` |
| `companion_protocol.*` | `tool_protocol.*` |
| `CompanionAddress.*`, `defaultCompanionSocket()` | `AgentAddress.*`, `defaultAgentSocket()` |
| `tests/agent/companion_test.cpp`, test names with "companion" | `tests/agent/tool_server_test.cpp`, new names |

`AgentServer` in the standalone app stays. It owns the `ToolServer` and starts it for the first question.

The other specs and documents tell the present state, so change them also: README, architecture, status, ADR 0002 (the
decision 7 and the consequences), F2, F5, F7 and the test instructions in `quality/`. In these instructions, the
GrooveLM app is the server for `octet_generate`.

## Tests

- All present tests of the server and of the provider pass with the new names.
- The socket path ends with `agent-2.sock`.
- The message without a server names the GrooveLM app. A test looks at the texts of all routes and of the provider: none
  contains "ompanion".
- `git grep -i companion` finds only this spec, the index of the specs, the feature list and the reason in ADR 0002.
