# X3Perf 1.10: node creation no longer forces a full walk (when the new nodes are idle)

Game behaviour otherwise as 1.9.9 (Walk: Cached, Keys: Fast, Skip: all, profiler off).

In the real-play trip, fights turned most frames into full walks. The main reason: every
time the game creates a scene node (weapon fire, debris, effects, ships arriving), X3Perf made
that frame a full walk, about 18,000 frames in that hour. Most new nodes are not doing any
animation work yet when the walk comes round, and an idle node does nothing in the walk.

1.10 records each new node when the game finishes creating it, and at the next walk checks
whether any of them is active. Only then is a full walk needed. Destroyed nodes are dropped
from the list first, so freed memory is never read.

Three settings (Ctrl+Shift+F4 cycles, spoken):
- "Create: shadow" (start): frames stay full as before, but on frames where creations were
  the only reason, the cache is first checked against the full walk. Log: shadow_ok /
  shadow_bad (bad = the cache would have missed work; SHADOW-MISS lines in the cache log).
- "Create: on": those frames use the cache (the safety net still checks every 120th frame).
- "Create: off": as 1.9.9.

Build: `build.bat`. On load: "X 3 Perf 1 point 10 ready. ... Create: shadow."

## Test
1. X01 home sector, standing still, no SETA, ~5 minutes in shadow: shadow_bad must stay 0.
2. F4 -> "Create: on": ~5 minutes; then F4 F4 -> shadow -> on as wanted.
3. Best: fly somewhere busy / near a fight with "Create: on" and compare with "Create: off".
