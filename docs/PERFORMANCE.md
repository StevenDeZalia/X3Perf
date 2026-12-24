# Performance

All results: Dell Latitude 7430, X3TC 3.4 Steam, save X01 home sector, standing still, unless noted.
Updated 2026-12-24: walk fallback A/B on the desktop (overnight-1.19.24-desktop, below; in the chart);
slowest frames (Smoothness, below). 2026-12-23: the same whole-mod A/B on the owner's desktop (desktop-overnight-1.19.23, below;
in the chart). 2026-12-21: walk fallback (overnight-1.19.24, below). 2026-12-18: whole-mod gain measured
in one matched run (overnight-1.19.23); D3DX results 1.19.9-1.19.18; battle cache rebuilds.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/fps-dark.png">
  <img alt="Frame rate with the game's own code vs X3Perf in calm flight, big battles and very big battles, on the laptop and on the desktop" src="images/fps-light.png">
</picture>

## What each milestone saved

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="images/milestones-dark.png">
  <img alt="Frame time saved per frame by milestone. Calm flight: cached walk and fast maths 2.75 ms, collision skipping 0.20 ms, controller check 0.20 ms, D3DX cache and preshader skip 0.02 ms. Big battle (about 1,200 objects): cached walk -0.67 ms (a cost), collision skipping 1.67 ms, controller check 0.20 ms, D3DX cache and preshader skip 0.42 ms, walk fallback 1.62 ms" src="images/milestones-light.png">
</picture>

Walk and collision from overnight-1.19.23 (one matched run, calm and 1,200s rows); controller,
D3DX and preshader skip from their own matched tests (tables below); walk fallback from
overnight-1.19.24 (1,200s row). The tests ran at different times, so the bars are not exactly
additive. Charts made by [images/make-charts.py](images/make-charts.py).

## Whole-mod gain (overnight-1.19.23, 18.4 h, 112 battles)

All of X3Perf switched off (the game's own code) and on every 210 s; frame time matched by object
count, first 5 s after each switch left out. The OFF phase still passes through X3Perf's hooks, so
it is slightly slower than a truly stock game and these gains are slightly overstated.

| Situation | Off (game's code) | X3Perf | Frame time | Frame rate |
|---|---|---|---|---|
| Calm (under 500 objects) | 12.65 ms (79 fps) | 10.02 ms (100 fps) | -20.8% | +26% |
| 500-600 objects | 15.26 ms | 13.00 ms | -14.8% | +17% |
| Battle, 600+ objects | 19.15 ms (52 fps) | 17.84 ms (56 fps) | -6.8% | +7.3% |
| Battle, 1,000+ objects | 21.58 ms (46 fps) | 20.49 ms (49 fps) | -5.1% | +5.3% |
| Battle, 1,200+ objects | 23.01 ms (43 fps) | 21.86 ms (46 fps) | -5.0% | +5.2% |

### The same test on a desktop (desktop-overnight-1.19.23, 13.8 h, 83 battles)

The owner's desktop: Core i9-13900KS, 64 GB DDR5-6400, NVIDIA RTX 3090 Ti, Windows 11 24H2, game at
2560x1440, Automatic Quality Control off, driver frame-rate limits off. Same build (1.19.23), same
switching and the same matching as on the laptop.

| Situation | Off (game's code) | X3Perf | Frame time | Frame rate | Laptop frame time |
|---|---|---|---|---|---|
| Calm (under 500 objects) | 6.95 ms (144 fps) | 5.07 ms (197 fps) | -27.0% | +37% | -20.8% |
| 500-599 objects | 8.34 ms | 6.37 ms | -23.7% | +31% | -14.8% |
| Battle, 600+ objects | 10.48 ms (95 fps) | 8.59 ms (116 fps) | -18.1% | +22% | -6.8% |
| Battle, 800+ objects | 11.95 ms | 10.24 ms | -14.3% | +17% | |
| Battle, 1,000+ objects | 13.24 ms (76 fps) | 11.71 ms (85 fps) | -11.5% | +13% | -5.1% |
| Battle, 1,200+ objects | 14.93 ms (67 fps) | 13.39 ms (75 fps) | -10.3% | +12% | -5.0% |

Safety counters 0 throughout; key search 0 mismatches in 195 billion calls; D3DX cache 0
mismatches; preshader skip 0 differences; no crash. The gain is larger than on the laptop in every
bin. Not yet explained; one guess to test: the desktop runs the game's code faster, so the work
X3Perf removes is a larger share of a shorter frame. The walk fallback (1.19.24) was not in this run.

Above about 950 objects X3Perf's walk is slower than the game's own (1,000s 5.34 vs 5.18 ms, 1,400s
6.28 vs 5.37 ms) because most battle frames rebuild the cache (ROADMAP.md R-6); the battle gain there
comes from collision (3.0-4.4 ms -> 1.6-2.3 ms) and the D3DX and controller savings. Per-bin table:
overnight-1.19.23/README.md.
Full numbers and conditions per version: [CHANGELOG.md](../CHANGELOG.md).

## Walk fallback (overnight-1.19.24, 67.2 h analysed, 403 battles)

1.19.24 runs the game's own walk while most frames rebuild the cache (ROADMAP.md C-6). Fallback off
and on every 210 s, matched by object count. Not yet folded into the whole-mod table above, which
was measured without it; the fallback adds its gain on top of that table's battle rows.

| Objects | Frame, fallback off | Frame, on | Change | Walk off | Walk on | Game's own walk |
|---|---|---|---|---|---|---|
| Calm (under 500) | 10.46 ms | 10.48 ms | +0.2% | 3.12 ms | 3.13 ms | - |
| 700s | 14.69 ms | 14.40 ms | -2.0% | 5.46 ms | 5.27 ms | 5.60 ms |
| 900s | 16.48 ms | 15.60 ms | -5.3% | 6.38 ms | 5.64 ms | 5.66 ms |
| 1,000s | 17.26 ms | 16.12 ms | -6.6% | 6.70 ms | 5.74 ms | 5.70 ms |
| 1,200s | 18.69 ms | 17.07 ms | -8.7% | 7.20 ms | 5.89 ms | 5.80 ms |
| 1,500s | 20.70 ms | 18.63 ms | -10.0% | 7.68 ms | 6.17 ms | 6.02 ms |

Per-bin table: overnight-1.19.24/README.md. Frame times here are lower than overnight-1.19.23's at
the same object counts; the two runs used different scripts and lengths, so compare within a run.

### The same test on the desktop (overnight-1.19.24-desktop, 16.3 h)

1.19.24 with `WalkFallbackAB=210`, 2026-12-23 21:21 to 2026-12-24 13:36, 278 switches, battles up
to 1,512 objects, no gaps. Frame-weighted, matched by 100-object bin, first 5 s after each switch
left out; last column: seconds off / on.

| Objects | Frame, fallback off | Frame, on | Change | Walk off | Walk on | Seconds |
|---|---|---|---|---|---|---|
| Calm (under 500) | 4.88 ms | 4.89 ms | +0.2% | 1.19 ms | 1.19 ms | 20,335 / 20,612 |
| 700s | 7.90 ms | 7.77 ms | -1.6% | 1.94 ms | 1.87 ms | 1,446 / 1,406 |
| 900s | 9.73 ms | 9.39 ms | -3.5% | 2.49 ms | 2.29 ms | 574 / 820 |
| 1,000s | 10.66 ms | 10.22 ms | -4.2% | 2.77 ms | 2.44 ms | 281 / 719 |
| 1,100s | 11.53 ms | 10.91 ms | -5.4% | 2.95 ms | 2.47 ms | 239 / 353 |
| 1,200s | 12.38 ms | 11.87 ms | -4.1% | 3.11 ms | 2.55 ms | 75 / 137 |
| 1,300s | 13.30 ms | 12.48 ms | -6.2% | 3.17 ms | 2.54 ms | 41 / 40 |

- Same pattern as the laptop, smaller: -4 to -6% battle frame time from 1,000 objects up (laptop
  -6.6 to -10%), calm unchanged. The desktop's walk is less than half the laptop's (2.8 ms at
  1,000 objects against 6.7 ms), so there is less to save.
- Slowest frame per second: 5% better at 800+ objects, 11% better at 1,000+ (Smoothness, below).
- Safety over the run: 89,278 safety checks, 0 failures; snap / model / pending unsafe, stack,
  parent and key-search mismatches, uncovered frames all 0; D3DX cache 0 mismatches in 79.7 million
  checks; preshader skip 0 differences in 13.4 million checks; no crash.
- In the chart: the 1,000s and 1,200s bins (-4.2%, -4.1%) applied to the desktop's 1.19.23 X3Perf
  bars, as for the laptop: 85 to 89 fps at 1,000+ (+18% against the game), 75 to 78 fps at 1,200+
  (+16%). The 1,200s bin is thin (75 / 137 seconds).

## Smoothness: the slowest frames (rough, from existing logs; 2026-12-24)

Average frame rate is not what players feel most; the dips are. True 1% and 0.1% lows need every
frame's time, and X3Perf.log keeps one row per second (average and slowest frame), so this is a
rough first look (ROADMAP.md S-5): the slowest frame of each second, averaged over all seconds of
a phase, matched by object count, first 5 s after each switch left out. At 40-100 fps that is
roughly the slowest 1-2% of frames, close to a 1% low. Same runs as the tables above.

| Run, objects | Average frame, off / on | Slowest frame per second, off / on | Change | Seconds with a frame over 100 ms, per hour, off / on |
|---|---|---|---|---|
| Laptop, all features (overnight-1.19.23), calm | 12.7 / 10.1 ms | 16.0 / 15.5 ms | 4% better | 8.4 / 8.3 |
| Laptop, all features, 800+ | 20.4 / 19.2 ms | 24.4 / 30.4 ms | **25% worse** | 3.4 / 1.3 |
| Laptop, all features, 1,000+ | 21.6 / 20.7 ms | 25.9 / 32.9 ms | **27% worse** | 3.8 / 0.0 |
| Desktop, all features (desktop-overnight-1.19.23), calm | 7.0 / 5.1 ms | 10.6 / 10.8 ms | about the same | 38.8 / 29.6 |
| Desktop, all features, 800+ | 12.1 / 10.5 ms | 16.2 / 22.2 ms | **37% worse** | 56.5 / 59.4 |
| Desktop, all features, 1,000+ | 13.3 / 11.9 ms | 17.4 / 25.0 ms | **43% worse** | 54.0 / 52.5 |
| Laptop, walk fallback off / on (overnight-1.19.24), 800+ | 17.2 / 16.2 ms | 27.4 / 25.9 ms | 5% better | 5.0 / 3.2 |
| Laptop, walk fallback off / on, 1,000+ | 18.3 / 17.0 ms | 29.7 / 28.1 ms | 6% better | 7.5 / 4.9 |
| Desktop, walk fallback off / on (overnight-1.19.24-desktop), 800+ | 9.9 / 9.8 ms | 20.6 / 19.5 ms | 5% better | 21.9 / 14.9 |
| Desktop, walk fallback off / on, 1,000+ | 11.6 / 10.8 ms | 24.1 / 21.6 ms | 11% better | 26.8 / 20.0 |

What it shows:
- Calm: X3Perf raises the average and does not make the slowest frames worse.
- Battles (1.19.23 settings): the average improves, but the slowest frame in each second is
  25-43% slower than with the game's own code. Frame times become uneven: most frames take the
  fast cached walk, while frames that rebuild the cache pay for a full walk plus the census
  (about 7-8 ms of walk, against about 5.3 ms for the game's own walk). This is the cost that
  ROADMAP.md R-6 is removing.
- The walk fallback (1.19.24, on in the player build) already makes the battle dips 5-6% smaller
  on the laptop and 5-11% smaller on the desktop than without it, but it is not enough to close the gap: compared within each run, the
  slowest battle frames are still expected to be slower than the game's own.
- Long stalls (seconds containing a frame over 100 ms) are not made worse; on the laptop they are
  fewer in battle. The desktop shows about 30-60 such seconds per hour in both phases, calm
  included, so their cause is outside X3Perf (not yet investigated).

Caveats: the slowest frame of a second is drawn from more frames when the frame rate is higher,
which makes it slightly higher for the faster phase (most for the desktop calm rows); this is
small next to the battle differences. The OFF phase passes through X3Perf's hooks (as in the
tables above). A per-frame histogram in the log (ROADMAP.md S-5) will give true 1% and 0.1% lows.

## Method

- Timers: QueryPerformanceCounter around the walk, the collision pass and Present; TSC (`__rdtsc`,
  calibrated at start) for short sections; per-second rows in `X3Perf.log`.
- A/B within one session by shortcut or automatic switching (`ColABSeconds`).
- Collision results matched by object count (100-object bins).
- Sampling profiler (1.8+) to find where time goes; its numbers guide, the timers decide.

## References

| Hypothesis | Source | Measured result | Confirmed? |
|---|---|---|---|
| Vectorised slerp is faster than x87 | General SIMD knowledge (no manual cited) | ~8x per call in isolation; -12.8% walk in game | Yes (1.4, 1.5) |
| Prefetching scattered nodes hides memory latency | General (no manual cited) | Cached walk faster with prefetch; distance 3-16 made no difference | Yes / distance: no effect (1.9.7) |
| Game thread on E-cores slows battles | Intel hybrid behaviour | E-core share 44% -> 4% with "Best performance", but the same work per frame at matched load | No effect at matched load (1.11) |

No change so far has relied on a specific manual section. Future citations go here with document,
section and revision (pinned in STYLE_GUIDE.md).

## Baseline (unmodified game behaviour)

| Measurement | Value | Source |
|---|---|---|
| Scene walk, X01 home sector | 4.95 ms per frame (~54,000 nodes, ~12,300 animated) | 1.5, x87, game's walk |
| Frame rate, same spot | ~85 fps | 1.7.6 / 1.8 ORIGINAL |
| Collision pass, calm (~450 objects) | ~0.85-0.89 ms | 1.13, 1.18.2 off |
| Collision pass, 1,200 objects | ~3.8 ms | 1.18.2 off |
| Controller polling, no controller | ~0.21 ms per frame | 1.18.1 |

## Current results

| Measurement | Without | With | Change | Conditions | Confidence |
|---|---|---|---|---|---|
| Scene walk (all walk features) | 4.95 ms | 2.4-2.7 ms | about -48% | X01 home, standing still; 1.9.8, 17 h overnight 2.40-2.47 ms | CONFIRMED |
| Rotation maths (Auto/AVX) | 4.94 ms walk | 4.31 ms | -12.8% | 1.5, 2 h session | CONFIRMED |
| Key hints + prefetch | 3.65-3.83 ms | 3.41-3.48 ms | -0.27 ms | 1.9.1, CACHED walk | CONFIRMED |
| Loose-list skip | 3.22-3.24 ms | 2.56-2.68 ms | about -0.6 ms | 1.9.8 | CONFIRMED |
| Collision pass, calm (400s) | 0.89 ms | 0.60 ms | -33% | 1.18.2, ~90,000 s per mode | CONFIRMED |
| Collision pass, 800s | 2.22 ms | 1.21 ms | -45% | 1.18.2 | CONFIRMED |
| Collision pass, 1000s | 2.97 ms | 1.60 ms | -46% | 1.18.2 | CONFIRMED |
| Collision pass, 1200s | 3.76 ms | 1.96 ms | -48% | 1.18.2 | CONFIRMED |
| Collision pass, 1500s | 5.00 ms | 2.52 ms | -50% | 1.18.2 | CONFIRMED |
| Frame time, calm | 10.96 ms | 10.81 ms | -1.4% | 1.18.2 (collision only) | CONFIRMED |
| Frame time, 1200-1500 objects | 24.1-27.7 ms | 22.4-25.1 ms | -7 to -9% | 1.18.2 (collision only) | CONFIRMED |
| Controller check | 21.0 ms/s in XInput | 0.18 ms/s | ~0.2 ms per frame | 1.18.1 (On ran ~20 s); 1.18.2 65 h at 0.22 ms/s | HIGH |
| Frame rate, home sector | ~85 fps | ~100-107 fps | about +20% | walk features; 1.9.8 | HIGH (fps drifts) |
| D3DX lookup cache (GetParameterByName, IsParameterUsed) | 0.128 / 0.036 us per call | 0.044 / 0.024 us | ~0.07-0.08 ms per battle frame | 1.19.10, 1.19.11; 0 mismatches | CONFIRMED |
| Preshader skip: EvaluatePreShader, battle 700+ objects | 0.349 ms per frame | 0.222 ms | -0.13 ms | 1.19.14 A/B | CONFIRMED |
| Preshader skip: EvaluatePreShader, 1,300+ objects | 0.62 ms per frame | 0.23 ms | -0.39 ms | 1.19.14 A/B | CONFIRMED |
| Preshader skip: battle frame time | | | -1.9% (-0.35 ms); calm -0.2% | overnight-1.19.14: 17.8 h, 121 battles, matched by object count; 0 differences in 2.4 million checks | CONFIRMED |
| All of X3Perf, calm | 12.65 ms | 10.02 ms | -20.8% frame (+26% fps) | overnight-1.19.23, matched | CONFIRMED (slightly overstated: OFF keeps the hooks) |
| All of X3Perf, battles 1,000+ objects | 21.58 ms | 20.49 ms | -5.1% frame (+5.3% fps); the earlier estimate of +11-13% was too high | overnight-1.19.23, matched | CONFIRMED (slightly overstated) |
| Walk fallback, battles 1,000+ objects | 17.26-20.70 ms | 16.12-18.63 ms | -6.6% to -10% frame | overnight-1.19.24, matched; calm +0.2% | CONFIRMED |

## Battle load: shots (1.18.3)

One x3perf.battle (129 s of fighting): 2,550 shots fired, peak 50-72 per second, peak 974 in flight,
average lifetime 18.1 s (many expire at ~20 s without hitting). Long lifetimes, not a high firing
rate, are what fill the collision lists: each shot in flight is paired with the ~450 objects of the
sector. One battle only; peaks varied from ~800 to ~1,400 across the 1.18.2 weekend run.

## Battle load: cache rebuilds (overnight-1.19.5 and overnight-1.19.14)

About 115 battles in each run. The cached walk is used for 98% of frames calm but much less in
battle; the other frames rebuild the cache with a full walk:

| Objects | Frame | Walk | Cached walk | Rebuild walk | Frames rebuilt |
|---|---|---|---|---|---|
| Under 600 | 10.7-11.0 ms | 2.5-2.7 ms | 2.5 ms | 5.5 ms | under 1% |
| 800-1,000 | 18.2-18.6 ms | 4.8-5.1 ms | 2.4-2.5 ms | 6.6-6.8 ms | 57-59% |
| 1,200-1,500 | 22.9-23.4 ms | 6.2 ms | 2.4-2.5 ms | 6.9-7.0 ms | 81-84% |

Median per battle (800+ objects): the walk costs 2.9-3.0 ms per frame more than a cached walk
would. 1.19.19 (one battle) found three causes for 99.8% of rebuilds: a new object appearing, an
object destroyed, a root list re-sorted. ROADMAP.md R-6.

## Where the time goes (1.18 profile, ms per frame)

| Item | Calm (~10 ms frame, ~450 objects) | Battle (~1,000-1,200 objects) |
|---|---|---|
| Game code | 5.87 | 11.18 |
| X3Perf (mostly the cached walk it does instead of the game's walk) | 2.25 | 5.56 |
| ntdll | 0.85 (0.44 = waiting inside the Intel D3D9 driver) | 0.79 |
| D3DX (internal functions, no export names) | 0.34 | 1.33 |
| Intel driver + d3d9 | 0.40 | 1.28 |

The 0.44 ms "ntdll" item is `ZwWaitForAlertByThreadId` called from `SleepConditionVariableSRW`
inside the Intel driver: the game thread waiting on the driver, not work that can be removed here.

## Optimisation history

| Version | Change | Effect | Kept? |
|---|---|---|---|
| 1.2-1.3 | Exact replacement walker skipping idle nodes | None (5.44 vs 5.45 ms) | Kept as the base for the cache |
| 1.5 | Fast rotation maths | -12.8% walk | Yes |
| 1.7.6 | Cached active-node walk + prefetch | -18% walk, +6-7% fps | Yes |
| 1.8.1 | Root filter (direct compare + bit filter) | -4% walk | Yes |
| 1.9.1 / 1.9.2 | Key hints + key prefetch | -0.27 ms | Yes |
| 1.9.4 | Millisecond loop shortcut | Negligible in normal play | Yes (harmless) |
| 1.9.7 | Prefetch distance 3/6/10/16 | None | Distance stays 6 |
| 1.9.8 | Loose-list skip | -0.6 ms (-20%) | Yes |
| 1.9.9 | Scene-list skip | -0.05 ms | Yes (harmless) |
| 1.10 | Partial create | Battles stay cached more often | Yes |
| 1.12 | Pending check without tree table | -0.69 ms on heavy full walks | Yes |
| 1.15-1.15.3 | Collision skipping, live walk | Slower calm, -5 to -16% battle | Superseded |
| 1.17-1.17.3 | Trusted-order collision skipping, compact records | -25% calm, -41 to -46% battle | Yes |
| 1.18.1 | Controller "not connected" cache | ~0.2 ms per frame | Yes |
| 1.19.6 / 1.19.7 | Link-time code generation | Battles slower (+2.4 to +4.3% frame) | No (decision 0008) |
| 1.19.8 | Shot counter off by default | Up to 0.08 ms per battle frame | Yes |
| 1.19.10 / 1.19.11 | D3DX lookup cache | ~0.07-0.08 ms per battle frame | Yes |
| 1.19.14 / 1.19.15 | Preshader skip (on by default from 1.19.15) | -1.9% battle frame | Yes |
| 1.19.16 | GetTechniqueByName out of the lookup cache | ~0.01 ms (the cache was slower than D3DX) | Yes |
| 1.19.17 | EvaluateAssignment skip (measured) | Nothing skippable; 0.06 ms at most | No (E-14) |
| 1.19.18 | Repeated SetMatrix / SetVector skip (measured) | 0.007 ms per battle frame | No (E-15) |

## Measurement pitfalls

- Shadow-check artefacts (1.14, 1.14.1): zeroed positions for flagged objects and counting two kinds
  of reject as a disagreement produced false "stale" reports. Log the first cases in full first.
- Profile shares over-promise: 1.8.1 removed 29% of X3Perf's walk samples but only 4% of walk time;
  1.12's projected 2 ms saving was 0.7 ms.
- Instructions removed are not time saved when the work is memory-bound (1.2/1.3, 1.9).
- Frame rate drifts a few fps in one spot; compare milliseconds of the measured part.
- Power plan changes where the game thread runs (P- vs E-cores); keep it fixed across a test.
- Long runs drift (calm frame +0.5 ms over 65 h, both modes): compare modes in the same period.
- Do not derive a count from an assumed lifetime: "in flight" divided by a guessed 2-5 s gave
  8,000-20,000 shots per battle; the counter measured 2,550 with ~18 s lifetimes.
