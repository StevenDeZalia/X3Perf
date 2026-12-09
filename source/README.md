# X3Perf 1.7.5: CACHED mode (the game uses the cached node list)

Built on 1.7.4 (0 UNCOVERED over 36,645 frames; 1.7.3: 0 over 80,914).
History and details: top of X3Perf.cpp, ..\CHANGES.md, ..\1.7\DESIGN.md.

## What is new
- Walk mode CACHED: on clean frames the game's per-node work runs only for the cached
  nodes, root by root, instead of walking ~54,000 nodes. Any change (hooks) = full walk.
  A root whose order changed = full walk from there. A change during the walk = full walk
  from the current node on (exact original order).
- Root nodes moving between root lists no longer force a rebuild (the cached walk checks
  root order itself). 1.7.4 lost many frames to this outside the home sector.
- Safety net: in CACHED, every 120th frame is a full walk checked against the cache. Any
  failure: "Cache off. Safety check failed." and the session continues with full walks.
- REPLACEMENT still simulates CACHED every frame (CACHE-COMPARE) with the same logic.

## Hotkeys (Fn Lock on)
Ctrl+Shift+F7: REPLACEMENT <-> CACHED ("Walk: Cached" / "Walk: Replacement").
Others as before (F10 ORIGINAL <-> REPLACEMENT, F11 math path, F8 math compare).

## Test plan
1. X01, starts in REPLACEMENT (CACHE-COMPARE). 2 minutes in the home sector:
   `uncovered_frames` must stay 0 with the new root rule.
2. Ctrl+Shift+F7 -> "Walk: Cached". Home sector A/B: about 60 s Cached, 60 s Replacement,
   a few times, same spot. Compare `walk_ms_avg` and frames per second.
3. Stay in Cached: dock, undock, a gate jump and back. Listen for "Cache off" (should not
   happen). `safety_failures` must stay 0.

## New log columns
`cached_frames`, `walk_ms_cached_avg`, `walk_ms_full_avg`, `cached_root_fallbacks`,
`cached_resumes`, `safety_checks`, `safety_failures`, `cache_off`.
Note: walk_ms_full_avg in CACHED includes the bookkeeping that rebuilds the cache.
