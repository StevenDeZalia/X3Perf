# X3Perf 1.9.6: profile the current build

Same code and game behaviour as 1.9.5 (Walk: Cached, Keys: Fast, Loop: Fast); the ini turns
the 1.8 sampling profiler back on (Profile=1, X3Perf-profile.log, cumulative every 60 s).
Purpose: see where the remaining ~3.3 ms of the cached walk goes now that the key search is
gone and the key data is prefetched, and pick the next target from that.
The profiler costs a few fps, so this run is not for frame-rate comparisons.

Build: `build.bat`. On load: "X 3 Perf 1 point 9 point 6 ready. ..."

## Test
X01 home sector, standing still, no SETA, walk Cached: 8-10 minutes. Then quit.
