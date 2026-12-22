# 0001: Patch in memory from an injected DLL, with byte-signature checks

- **Status:** Accepted
- **Date:** 2026-12-07
- **Version:** 1.0

## Context

The goal is to speed up X3TC 3.4 without touching Egosoft's files and without risking saves.

## Options considered

- Patching X3TC.exe on disk: permanent, hard to undo, distributes modified game code.
- A proxy DLL (for example `d3d9.dll`): loads automatically, but stays in the game folder.
- Injecting a DLL into the running game: nothing on disk changes; closing the game removes it.

## Decision

An injector loads `X3Perf.dll` into the running game. Every patch site is checked byte for byte
before it is changed; a mismatch leaves that feature off. Writes happen with the game's other threads
suspended.

## Consequences

- Each session needs the injector run after the game starts.
- Only the exact Steam 3.4 exe is supported; anything else safely installs nothing.
- Saves made with X3Perf load normally without it (checked 2026-12-08).
