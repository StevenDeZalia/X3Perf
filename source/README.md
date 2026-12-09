# X3Perf 1.9.5: time the second per-frame pass over the scene nodes

Game behaviour as 1.9.4 (Walk: Cached, Keys: Fast, Loop: Fast). Measurement only.

Besides the animation walk we cache, the engine walks the scene nodes a second time every
frame, in the render routine: for every scene, every root node, the recursive 0x47C000 visits
every child and does work only for nodes with flag 0x800 (found in our exe; the other
projects' notes pointed at it for Albion Prelude). 1.9.5 puts a timestamp before and after
that loop and logs:
- tf_calls: how many times the loop ran in that second (expected: once per frame)
- tf_ms_avg: its average time

If it costs a millisecond or more, it is the next candidate for the same treatment as the walk
(visit only the nodes that do work).

Build: `build.bat`. On load: "X 3 Perf 1 point 9 point 5 ready. ..."

## Test
X01 home sector, standing still, no SETA: 5 minutes. Then quit, or leave it running overnight
(SETA on): the timing is cheap (two timestamps per frame) and the 1.9.4 overnight checks still
apply.
