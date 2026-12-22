# 0007: No C++ exceptions; SEH only around game-memory reads

- **Status:** Accepted
- **Date:** 2026-12-14
- **Version:** all (recorded with the development standards)

## Context

Google's style guide forbids C++ exceptions; the C++ Core Guidelines build error handling on them.
X3Perf runs inside a game that is not built for exceptions passing through its frames, and it reads
game memory that can change under it.

## Options considered

- C++ exceptions for error handling.
- Return values for errors; structured exception handling (SEH) only where a game-memory read can fault.

## Decision

No `throw` in X3Perf. Errors are return values. `__try` / `__except` wraps reads and walks of game
memory; on an exception the feature returns to the game's own code.

## Consequences

- A bad pointer turns a feature off instead of crashing the game.
- Functions using `__try` cannot hold C++ objects with destructors (an MSVC rule), so such code is
  split into small helpers.
