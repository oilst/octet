# ADR 0001: One Csound instance for each loaded track version

Status: accepted by the owner. It changes C1 and C4.
Date: 25 December 2026

## Context

The first text of requirement C1 said that one Csound instance plays all tracks. The first text of C4 said that new
versions compile into the running instance. H7 says that the audio thread does no allocation, locking or compiling.

We measured both arrangements with Csound 7.0.0 on an Apple silicon Mac: 8 tracks, 48 kHz, ksmps 32, a
moogladder voice and a reverb in each track.

| | One shared instance | One instance per version |
|---|---|---|
| CPU, steady | 13.5% of one core | 13.3% of one core |
| Allocations and frees on the audio thread, steady | 0 | 0 |
| Allocations and frees on the audio thread during 20 asynchronous compiles | 14,721 | 0 |
| First note of a new version | 3 allocations, 0.83 ms for four blocks | done before the switch |

The cause is in Csound. `csoundCompileOrc` with `async = 1` parses on the caller, but it merges the result in
`csoundPerformKsmps`, on the audio thread. The synchronous form holds the API lock that the audio thread needs.

The original `csoundPerformKsmps` also takes this API lock for each frame of 32 samples. With one instance for each
version, no other thread uses the instance at that time, so the lock is always free. It is a lock nevertheless, and H7
forbids it.

## Decision

Each loaded track version has its own Csound instance. A thread that is not the audio thread creates it, compiles it,
and plays it silently, so that Csound allocates its memory. This is the worker, or a temporary load thread when the
playback settings change. Then the audio thread takes it with an atomic pointer exchange.

`cmake/PatchCsound.cmake` removes the API lock from `csoundPerformKsmps`. This is permitted only because one thread at a
time uses an instance. The option `realtime` of Csound also removes the lock, but then notes start on a different
thread, and the output is not the same in each pass (H3).

## Consequences

- Tests find no allocation and no mutex lock in `render()`, also during a release, a reset and a runtime error (H7).
- GrooveLM needs its own build of Csound. A library without the patch works, but it takes a free lock in each frame.
- A compile error or a runtime error of one track cannot change a different track.
- The old version rings out in its own instance (B5, B8).
- The backend contract does not change. S7 already forbids the assumption of a shared engine.
- Each loaded version uses its own memory. Only the current version and versions that ring out are loaded. Each instance
  has a limit of 64 MB up to 48 kHz. With 16 tracks, the current versions use 1 GB at most. Above 48 kHz, the limit
  increases with the sample rate.
- The time of each instance can be measured alone. The engine uses this to find and stop the track that needs too much
  processor time, and the other tracks continue (Q9). See [Architecture](../architecture.md).
- One instance on the audio thread cannot be interrupted. If one block of a track takes much longer than its audio, that
  block is late. The overload protection acts only after it, and only if the overload continues.
- The requirements document has a new text for C1 and C4, which agrees with this decision.
