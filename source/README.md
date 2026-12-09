# X3Perf 1.9.7: prefetch distance experiment

Game behaviour as 1.9.5 (Walk: Cached, Keys: Fast, Loop: Fast), profiler off.

The 1.9.6 profile showed the CPU often waiting on the prefetch instructions themselves: its
queue of outstanding memory requests fills up (up to ~25 lines are requested per node), and
some nodes still are not loaded when their turn comes. The distance (how many nodes ahead
we request) has been fixed at 6 since 1.7.6. 1.9.7 lets it be changed in game:

- Ctrl+Shift+F2 cycles 6 -> 10 -> 16 -> 3 -> 6 ("Distance 10", ...). Logged as pf_dist.

Prefetching never changes results, only timing.

Build: `build.bat`. On load: "X 3 Perf 1 point 9 point 7 ready. ..."

## Test (X01 home sector, standing still, no SETA, walk Cached)
About 3 minutes at each distance, pressing Ctrl+Shift+F2 between them:
6 (as loaded) -> 10 -> 16 -> 3 -> 6. Then quit.
