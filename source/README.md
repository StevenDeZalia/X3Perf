# X3Perf 1.7.6: CACHED with full-node prefetch

1.7.5 A/B (X01 home sector, standing still): ORIGINAL 4.69 ms walk / 82.9 fps,
CACHED 4.96 ms / 82.7 fps. The cache was correct (0 safety failures) but not faster:
the per-node work waits for memory, because the cached walk jumps straight to each node
and only 2 of its ~7 used cache lines were prefetched (the tree walk touches them on the
way). 1.7.6 prefetches all 7 lines (offsets from Ghidra) 6 nodes ahead. Nothing else
changes. Default ini now starts in CACHED (Ctrl+Shift+F7 -> Replacement,
Ctrl+Shift+F10 from Replacement -> Original).

Build: `build.bat`. On load: "X 3 Perf 1 point 7 point 6 ready. Walk: Cached ...".

## A/B (same spot, standing still, no SETA)
Cached 60 s -> F7 (Replacement) + F10 (Original) 60 s -> F10 + F7 (Cached) 60 s ...
Compare walk_ms_avg and frames per second of the CACHED and ORIGINAL blocks.

## Overnight
Leave it in Cached, home sector, SETA on, laptop plugged in. safety_failures must stay 0.
