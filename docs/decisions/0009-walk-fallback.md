# 0009: Use the game's own walk while most frames rebuild the cache

- **Status:** Accepted
- **Date:** 2026-12-21
- **Version:** 1.19.24 (on by default)

## Context

In battle most frames rebuild the cached walk (a full walk plus census, ~6.7-7 ms), which costs
more than the game's own walk (~5.2-6 ms). overnight-1.19.23 measured X3Perf's walk slower than
the game's above about 950 objects (ROADMAP.md R-6).

## Options considered

- Leave it until incremental cache updates exist (R-6 step 2).
- Step 1b: when most recent frames rebuild, run the game's own walk for a while, then try the
  cache again.

## Decision

`WalkFallback=1`: when at least 63% (`WalkFallbackPct`, the break-even share) of the last 30 CACHED
frames rebuilt, the next 240 frames (`WalkFallbackHold`) run the game's own walk, then the cache
is tried again. overnight-1.19.24 (67 h analysed, 403 battles, fallback off / on every 210 s):
battle frame -6.6% to -10% at 1,000+ objects and -2% to -5% at 700-999; calm unchanged within
0.3%; all safety counters 0. Two conditions written before the test were narrowly missed: the
walk with the fallback is 0.7-2.5% slower than the game's own walk (17-28% slower without it),
and the fallback started about 70 times in 67 calm hours (0.09% of calm frames). The owner chose
to keep it on (2026-12-21).

## Consequences

- Big battles run faster now, before step 2.
- Fallback frames show as mode ORIGINAL in X3Perf.log; three columns count the fallback.
- Step 2 must be measured against the fallback, not against the always-cached walk.
