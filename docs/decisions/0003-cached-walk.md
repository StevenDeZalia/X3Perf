# 0003: Cached active-node walk with periodic safety walks

- **Status:** Accepted
- **Date:** 2026-12-08
- **Version:** 1.7.5 / 1.7.6

## Context

The per-frame scene walk visited ~54,000 nodes for ~12,300 that animate (4.95 ms in the home
sector). Skipping idle nodes in an exact re-implementation gave no gain (1.2/1.3): the traversal
itself was the cost.

## Options considered

- Faster traversal of the full tree: no gain measured.
- A cached list of active nodes, kept correct by hooking every function that changes the tree.

## Decision

Cache the active nodes per root. 18 change hooks (found with Ghidra and a hardware-breakpoint writer
trace, which revealed the unhooked root sort 0x47D250) mark the cache dirty only when a change can
matter. Every 120th cached frame is a full walk checked against the cache; any failure turns the
cache off for the session.

## Consequences

- -18% walk at first (1.7.6), about -48% with later additions.
- 16.4 h overnight: 46,168 safety checks, 0 failures; later runs likewise.
- Any new tree-changing code path in the game must be found before the cache can be trusted there;
  the safety walk is the backstop.
