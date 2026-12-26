# ADR 0002: Three ways to a model behind one interface

Status: accepted.
Date: 25 December 2026

## Context

GrooveLM needs a model that writes the tracks. The requirements ask for two kinds of connection:

- A model API with a key of the user (M3).
- An agent tool that the user already has, for example Antigravity, without a key (M2).

A plugin runs in the process of a host. It must not start processes (M2), and it must not block the host (M7). Some
hosts run plugins in a sandbox.

## Decision

1. **One interface.** `ModelProvider` has the functions `send`, `refresh`, `status` and `models`. The generation code
   in `SessionController` uses only this interface (M1).
2. **Three providers, in this order on the first run.** The Claude API is the recommendation. OpenRouter is a second API
   with the models of many companies. Antigravity is an experimental way.
3. **The controller has the steps.** A generation has these steps: read the prompt, write, check, repair one time,
   load. Each request has its own thread and a `CancelToken`. The limit of 150 seconds is for all requests of one
   generation together (G10).
4. **The names go first, always to the same small model.** A small request replaces the names of artists and songs (G2).
   Only its result goes to the next step. On both APIs, Claude Haiku 5.5 does this, for each selected model. One known
   model is more reliable for this step than some hundred possible ones. The first-run screen tells this to the user.
5. **A generation does not block the track.** The user can listen to other versions, and the generation continues. The
   new version plays when it is ready.
6. **A part with a silent knob plays at once.** The model repairs it at the same time (K7). The repaired part takes over
   at the start of the loop. It does not undo the work of the user: after a change of a knob, a step or the version, it
   goes only into the version list.
7. **A local server starts the agent tool.** It listens on a Unix domain socket in the user folder, with permissions for
   this user only. A TCP port would be open for each web page and each other user of the computer. The server starts the
   agent tool for each request, in an empty folder, with all tools of the agent off. The standalone app has this server.
   A plugin must not start a process. In a DAW, the user opens the standalone app by hand, and the plugin uses its
   server. An earlier version also had a small companion app with the same server. It is gone (F11), because the
   standalone app already does its work, and one app is easier for the user. A request with audio uses the Agent Client
   Protocol of the same tool, because the headless mode accepts only text. A custom agent without tools and a hook that
   denies each tool keep the tools off. If a tool runs, the server stops the request.
8. **The keys are in the keychain of macOS.** The settings file has the choice of the provider and of the model, and a
   random text that tells other programs with GrooveLM about a new key. It never has a key, and a session also never has one
   (M5).
9. **Nothing goes to a provider before the user selects one.** The first-run screen tells which data goes to the
   provider (Q8). If the user goes back to "Work without a model", all generations stop.
10. **OpenRouter gets a data rule with each request.** `data_collection` is always `deny`. It excludes the companies that
    collect the data of the users. There is no switch for it. Some models are then not available.
11. **Audio goes out only after the user loads a file and permits the upload.** Only the first writing request has it. A
    model that accepts no audio gets only measured values, and the interface tells this.

## Consequences

- The release has only one app. A user of an agent tool in a DAW must keep the standalone app open.
- macOS connects a keychain item with the program that wrote it. If a different host reads the key, macOS asks the user
  for permission.
- In a host with a sandbox, the socket or the network can be blocked. The user gets a message. The settings and the
  first-run screen are then separate for this host.
- If a Claude model refuses a request, the Claude API can use a different Claude model for the answer. The version list
  shows the model that answered.
- Claude Opus 5.6 is not available for an organization with zero data retention, because Anthropic keeps the data of
  this model for 30 days.
- GrooveLM has tests only with some models. It marks all others as not tested. The list of OpenRouter shows the Gemini
  models at once, because the owner wants to use them. The user must ask for the other models without a test.

## Known risk

The [FAQ of Antigravity](https://antigravity.google/docs/faq) permits programs to call the unmodified command line tool
in its headless mode. It forbids the use of the tool as a "raw model proxy" for an "inference backend". The server
sends one prompt and takes one answer, without tools. This use is near the forbidden one, and Google can stop the
account of the user. For this reason, the way is experimental and never the recommendation. The FAQ also permits the
Agent Client Protocol. The same limit about a raw model proxy applies.
