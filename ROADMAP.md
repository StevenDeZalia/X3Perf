# Roadmap

What the project is trying to achieve, the current thinking on how, the tests that check each idea,
and what they found. Every line of work goes through the same four steps:

1. **Goal:** what we want, and the number that shows it (ms per frame of a named part, matched by
   object count in battles).
2. **Hypothesis:** where we think the time goes and what would remove it, with a confidence label.
3. **Test:** the build and method, and the result that would **confirm** or **reject** the idea,
   written down before the test is run.
4. **Result:** the measured numbers, with links to the version (CHANGELOG.md), experiment (E-n) or
   decision (NNNN), and the status.

Status words: **Active** (being tested now), **Next**, **Idea** (no test yet), **Confirmed** (kept),
**Rejected** (not kept; listed so nobody retries it blindly), **Waiting** (outside our control).

Confirm and reject conditions are written before testing from 2026-12-15 onward. For earlier work
the condition was not written down, so only the result is given.

Full numbers and conditions: [CHANGELOG.md](CHANGELOG.md). Summary of results:
[PERFORMANCE.md](PERFORMANCE.md). Failed approaches in detail: [docs/experiments](docs/experiments/README.md).

## Overall goal

Make X3: Terran Conflict 3.4 (Steam) run faster, above all in large battles, without changing how
the game behaves. Every change is either exact (the game gets the same answers) or proven safe by a
shadow check that runs alongside it and counts disagreements, which must stay 0.

Where the time goes today (1.18 profile; D3DX from 1.19.9):

| Part | Calm (~10 ms frame) | Battle (~21-25 ms frame) | Line of work |
|---|---|---|---|
| Game code | 5.87 ms | 11.2 ms | R-2 and later ideas |
| X3Perf's cached walk (instead of the game's walk) | 2.25 ms | 5.56 ms | R-3 |
| Collision pass (skipping on) | 0.60 ms | 1.6-2.5 ms | R-4 |
| D3DX effect framework | ~0.7 ms | ~2.5 ms (upper bound) | R-1 |
| Intel driver + d3d9 | 0.40 ms | 1.28 ms | Outside our control |
| Driver wait inside ntdll | 0.44 ms | | Outside our control |

## Summary

| No. | Line of work | Status | Gain so far |
|---|---|---|---|
| R-6 | Cache rebuilds in battle | **Active** (step 1b kept as C-6; step 2a: 1.19.26 patch shadow with the root lists) | |
| R-1 | D3DX effect work in battle | Steps done; one idea left (step 5) | Lookup cache ~0.07-0.08 ms; preshader skip: battle frame -1.9% (-0.35 ms) overnight |
| R-2 | Game function 0x4B1370 | Idea | |
| R-3 | Pose code in the cached walk | Idea | |
| R-4 | Faster collision scan (SIMD over the compact records) | Idea | |
| R-5 | Memory growth in long sessions (KI-4) | Idea | |
| C-1 | Scene walk: cached active-node walk | Confirmed | Walk 4.95 -> 2.4-2.7 ms (about -48%) |
| C-2 | Rotation maths (slerp) | Confirmed | Walk -12.8% |
| C-3 | Collision pass: skip certain rejects | Confirmed | -33% calm, -45 to -50% at 800-1,500 objects |
| C-4 | Controller polling with no controller | Confirmed | ~0.2 ms per frame |
| C-5 | Shot counter off by default | Confirmed | Up to 0.08 ms per battle frame |
| C-6 | Walk fallback in big battles (R-6 step 1b) | Confirmed (two conditions narrowly missed) | Battle frame -6.6% to -10% at 1,000+ objects |
| X-1 | Link-time code generation | Rejected | Battles slower |
| X-2 | Game thread on P-cores | Rejected | No gain at matched load |
| X-3 | Collision skipping by following live pointers | Rejected | Superseded by C-3 |
| X-4 | Longer prefetch distance | Rejected | No effect |
| X-5 | Caching the transform pass | Rejected | Too small (0.098 ms) |
| X-6 | Multi-threading the engine | Rejected (not tested) | |
| X-8 | Skipping EvaluateAssignment preshader runs (R-1 step 4) | Rejected | Nothing skippable; 0.06 ms at most |
| X-9 | Skipping repeated SetMatrix / SetVector values (R-1 step 3) | Rejected | 0.007 ms per battle frame at most |

## Active and next

### R-6: Cache rebuilds in battle

- **Goal:** more battle frames on the cached walk. Measured as the share of frames rebuilt and the
  walk time per frame, matched by object count (X3Perf.log: `rebuild_frames`, `cached_frames`,
  `walk_ms_avg`).
- **Evidence (both overnight runs, about 115 battles each, overnight-1.19.5 and
  overnight-1.19.14):** cached frames are 98% of frames calm but 41-42% at 800-1,000 objects,
  26-27% at 1,000-1,200 and 15-19% at 1,200-1,500. A rebuild frame walks in full and rebuilds the
  cache: 6.6-7.0 ms against 2.4-2.5 ms for a cached frame. Per battle (800+ objects) the median
  share of rebuilt frames is 68% (10th-90th percentile 44-76%), and the walk costs a median 2.9-3.0
  ms per frame more than a cached walk would (1.9-3.3 ms): about 13-15% of a 20-23 ms battle frame.
  New nodes run at ~1,250-2,600 per second in battle against ~11 calm. Session totals of the change
  hooks (overnight-1.19.14, 306,036 rebuilds) name the hooks involved, with overlap: NodeDestroy
  190,889 frames, NodeCreateA (new active node) 171,090, StartAnimB 168,128, AttachToObjA 167,293,
  ListSort 104,193, DetachFromObj 94,640, AttachToParent 90,568.
- **Evidence (overnight-1.19.23, all-features A/B, 112 battles):** above about 950 objects X3Perf's
  walk is slower than the game's own walk (1,000s 5.34 vs 5.18 ms, 1,200s 5.97 vs 5.30, 1,400s 6.28
  vs 5.37): a rebuild frame (full walk plus census, ~6.7-7 ms) costs more than the game's walk
  (~5.2-5.4 ms), and most battle frames are rebuilds. Below ~900 objects the walk still gains.
- **Evidence (overnight-1.19.24, walk fallback A/B, 403 battles):** running the game's own walk
  while most frames rebuild makes battle frames 6.6-10% faster at 1,000+ objects (C-6). Step 2
  is now measured against the fallback: it must beat the game's own walk (5.5-6 ms in battle in
  that run), not only the always-cached walk.
- **Hypothesis (MEDIUM):** most battle rebuilds come from a few kinds of change (ships, shots and
  effects created, attached and destroyed) that could be applied to the cache directly instead of
  rebuilding it from a full walk. Upper bound ~3 ms per battle frame; a realistic share depends on
  how the reasons combine per frame, which the totals cannot show.

| Step | Test | Confirm if | Reject if | Result | Status |
|---|---|---|---|---|---|
| 1. Why each rebuild happens | 1.19.19 (measurement): every rebuild frame's dirty hooks folded into 9 groups; per second frames per group (any / only), every group combination, relevant calls per group, rebuild walk time (X3Perf-rebuild.log). Calm + battle test, then an overnight run if the test is clean | One group, or a combination of at most two, covers at least 50% of rebuild frames at 800+ objects (frames whose reasons all fall in it): design an incremental cache update for it | No combination of two groups covers 25% of rebuild frames at 800+ objects: drop this approach | 1.19.19, one battle (63 s at 800+ objects, 1,929 rebuild frames): best two groups (destroy + sort) 39.8%, between the conditions. Anim, create and attach always come together (the hooks of one new object), so the groups describe three kinds of event: a new object appears (60% of rebuild frames), an object is destroyed (62%), a root list is re-sorted (32%). New objects and destroys alone cover 68.1%, all three 99.8%. In battle ~1,400 animation starts and ~1,600 destroys per second reach the hooks (~30 changes per rebuild frame) | Result in; to be confirmed by an overnight run before deciding |
| 1b. Fall back to the game's walk while rebuilds dominate | Built in 1.19.24. While most recent frames rebuild (e.g. over half of the last second's frames), run the game's own walk without the census for a while, then try the cache again. Removes the walk penalty above ~950 objects; a stopgap until step 2 | Battle walk at 1,000+ objects no slower than the game's (A/B matched by object count), safety 0 | Walk still slower than the game's, or calm frames lose the cache | overnight-1.19.24 (67.2 h analysed, 403 battles): battle frame -6.6% to -10% at 1,000+ objects, -2% to -5% at 700-999; calm unchanged within 0.3%; safety 0. Walk with the fallback 0.7-2.5% slower than the game's own walk in the same run (17-28% slower without it): narrowly misses "no slower". About 70 fallback starts in 67 calm hours (0.09% of calm frames), plus starts during each battle's clean-up | **Confirmed (C-6)**: kept on by default by the owner on 2026-12-21 with the two narrow misses recorded; decision [0009](docs/decisions/0009-walk-fallback.md) |
| 2. Apply new objects and destroys to the cache (shadow first) | 1.19.25 (measurement only): on each rebuild frame with a valid cache, re-walk without running anything only the roots that recorded changes touched (new nodes, destroys, attaches, animation starts, root-list sorts), keep every other root's cached nodes, and compare with the full walk (per root, order of cached roots, place of new roots); time the prediction. Short check, then an overnight run with the walk fallback off in that folder's ini | At 800+ objects at least 50% of rebuild frames predicted exactly (frames not compared count as not exact) and the prediction costs at most 1.5 ms per frame: build step 2b (use the patched cache) | Under 25% exact at 800+ objects, or the prediction costs 3 ms or more: drop this approach (the walk fallback stays) | overnight-1.19.25 (13.2 h, 79 battles): 39.7% of 156,511 rebuild frames exact at 800+ objects; prediction 0.175 ms (full walk 7.35 ms). Nodes predicted for a root never wrong (0 of 299,653 frames); every miss in the root lists: a new root not listed yet (84,181 frames) or the cached roots' order changed (114,497). Fixing both would leave ~99.8% exact | **Between the conditions**: content prediction confirmed; next step 2a, the same shadow taking root membership and order from the root lists, timed |
| 2a. Root membership and order from the root lists (shadow) | 1.19.26: as 1.19.25, but the prediction also reads the root lists to drop predicted roots that are not listed and to take the cached roots' order from the lists; the list read is timed with the prediction | At 800+ objects at least 50% exact (as step 2) and prediction plus list read at most 1.5 ms: build step 2b | Under 25% exact or 3 ms or more: drop | Short check (1.19.26, one battle): 99.8% exact at 800+ objects; cost ~1.40 ms (0.12 ms nodes + 1.28 ms reading ~12,100 listed roots) | **Active**: short check passed, sealed; decided by overnight-1.19.26 |

### R-1: D3DX effect work in battle

- **Goal:** less time in the D3DX effect framework per battle frame. Measured with the D3DX profile
  (`D3DXProfile=1`, X3Perf-d3dx.log), ms per frame per method.
- **Hypothesis (MEDIUM):** the game asks D3DX the same questions and sets the same values on every
  draw (848 effect draws per battle frame, ~140 calm), and D3DX redoes work each time:
  1. name lookups (`GetParameterByName("g_TexMatrix")`, `IsParameterUsed`, `GetTechniqueByName`)
     on every draw;
  2. `BeginPass` re-runs every preshader on every draw, even when none of its inputs changed (read
     from Microsoft's public symbols with Ghidra: BeginPass marks the pass's shader assignments dirty
     every time; EvaluatePreShader only unpacks changed inputs but always runs the interpreter);
  3. `SetMatrix` always marks dependants dirty, even for an unchanged value; matrix and vector sets
     repeat the last value 65-69% of the time.
- **Starting point (1.19.9, one battle):** BeginPass 1.42 ms per battle frame, of which the
  preshader interpreter 0.48 ms (~2 runs per draw); ApplyParameterBlock up to 0.77 ms; per-draw name
  lookups ~0.18 ms. Upper bounds: the profile's own wrappers add cost.

| Step | Test | Confirm if | Reject if | Result | Status |
|---|---|---|---|---|---|
| 1a. Cache name lookups | 1.19.10, 1.19.11: answers cached per effect, every 64th checked against D3DX | (Not written beforehand) | Any mismatch | 0 mismatches in 345,548 checks; GetParameterByName 0.128 -> 0.044 us, IsParameterUsed 0.036 -> 0.024 us; net ~0.07-0.08 ms per battle frame | Confirmed |
| 1b. Stop caching GetTechniqueByName | Seen in 1.19.11; removed in 1.19.16 | Test clean (0 cache mismatches, 0 skip differences, safety 0); saving (~0.01 ms per battle frame) too small for frame time | Any problem | Cached 0.060 us vs D3DX's own 0.046 us: the cache costs more. 1.19.16: 0 cache mismatches in 654,979 checks, 0 skip differences, safety 0 | Done |
| 2. Skip preshader runs whose inputs did not change | 1.19.12 (measurement only): for each run, count the inputs newer than the pass's last stamp; log runs with no inputs; log which state-manager class the game uses | At least 25% of runs have no changed inputs (projected saving at least 0.1 ms of the ~0.45 ms interpreter), so build a skip with a shadow check | Under 10% of runs skippable: drop step 2 | Battle: 49.8% of 614 runs per frame (700+ objects, 0.40 ms), 55.7% of 750 (1,000+, 0.48 ms); calm 26.2% of 103 (0.05 ms). No preshaders without inputs. State manager: the game's filtering one. Projected up to ~0.2-0.27 ms per battle frame (profile-inflated) | Confirmed (measurement) |
| 2b. Prove a skipped run would leave the same outputs | 1.19.13 shadow: for each unchanged-input run, copy the output constants (float, integer, bool registers in the block's memory) before the run and compare after; every 16th changed-input run checked as a control | 0 differences over a battle, and the control shows differences (the comparison works): build the skip | Any difference: drop step 2 | 1,993,100 unchanged-input runs checked, 0 different; control 64,731 of 220,248 different; nothing too big, no faults | Confirmed |
| 2c. Skip them | 1.19.14: own EvaluatePreShader hook; unchanged-input runs return at once; every 64th still runs and is compared (any difference turns the skip off); skip switched on / off every 30 s (A/B); profile off | 0 check differences, and EvaluatePreShader time at least 0.1 ms lower per battle frame with the skip on (matched by object count) | Any check difference, or a saving under 0.05 ms per battle frame | 3,072,327 skipped, 48,767 checked, 0 differences; EvaluatePreShader off / on: battle 700+ objects 0.349 / 0.222 ms per frame, 1300s 0.62 / 0.23. Frame time not comparable in one battle | Confirmed on time; frame time pending (overnight-1.19.14) |
| 2d. Frame-time effect and long-run safety of the skip | overnight-1.19.14: 16-hour battle loop, skip on/off every 210 s | 0 check differences over the night; frame time matched by object count no worse with the skip on: make it the default | Any difference, or frame time worse with the skip on | 17.8 h, 121 battles: 0 differences in 2,404,099 checks; battle frame -0.35 ms (-1.9%) matched by object count; calm -0.2%; all safety counters 0 | Confirmed |
| 2e. Skip on by default | 1.19.15: built-in default D3DXPreSkip=1 | Calm + battle test clean (0 differences, safety 0) | Any problem | 2,787,975 skipped, 44,253 checked, 0 differences; safety 0; compare: only the default changed | Done |
| 4. Preshader runs from EvaluateAssignment (state expressions) | 1.19.17 (measurement): EvaluateAssignment hooked; runs, unchanged-input runs, runs without inputs, time and callers counted. ~640 interpreter runs per battle frame come from here (1.19.12 / Ghidra) | Unchanged or no-input runs at least 25% and projected saving at least 0.05 ms per frame (calm or battle): shadow check next | Under 10%, or projected saving under 0.02 ms per frame: drop step 4 | 11.0 million runs, 0% with no changed input, 0% without inputs; one caller (CastAssignment); 0.023 ms per frame calm, 0.06 ms in battle | Rejected (E-14) |
| 3. Skip repeated SetMatrix / SetVector values | 1.19.18 (measurement): SetVector / SetMatrix wrapped; preshader runs whose changed inputs were only same-value sets counted and timed. Background: SetMatrix restamps even an unchanged value (decompiled); ~70% of SetMatrix and 66% of SetVector calls repeat the value; 1.19.13: 71% of changed-input runs still gave identical outputs | Step-3 runs save at least 0.05 ms per battle frame: shadow check next | Under 0.02 ms per battle frame: drop step 3 | 83.4 million sets, 69% repeating the value; but only ~6 preshader runs per frame had repeats as their only changed inputs (4.6% of changed runs calm, 2.0-2.2% in battle): 0.009 ms per frame calm, 0.007 ms in battle | Rejected (E-15) |
| 5. Compare preshader input values, not stamps | Not built. Background: 1.19.13 found 71% of changed-input runs give identical outputs, but 1.19.18 shows the game's repeated sets explain few of them; most restamps come from inside D3DX (for example ApplyParameterBlock replays). Idea: keep each preshader's last input values and skip the run when they match. First test would be a measurement build: how many changed-input runs have identical input values, and the cost of comparing them | Projected saving (matching runs' time minus comparison cost) at least 0.05 ms per battle frame: shadow check next | Under 0.02 ms per battle frame | Upper bound about 0.15 ms per battle frame before comparison cost | Idea |

Open questions for step 2: whether a skipped preshader's outputs survive until the next draw that
uses them (another pass may write the same registers), and how runs with no inputs behave (their
result should never change: MEDIUM). Both need a shadow mode (run the preshader, compare with the
kept result) before any skip goes live.

### R-2: Game function 0x4B1370

- **Goal:** less game time in the per-frame list walk at 0x4B1370.
- **Hypothesis (LOW):** like the scene walk (C-1), most of the listed items may need no work in most
  frames. Not yet read in detail.
- **Evidence:** 1.17.2 calm profile: 0.49 ms per frame; a per-frame list walk calling handlers.
- **Test:** none yet. First step would be a count of items and handler calls per frame, and how many
  do nothing.
- **Status:** Idea.

### R-3: Pose code in the cached walk

- **Goal:** less per-node work in the cached walk (~3.4 ms of it in 1.7.6; the walk is now 2.4-2.7 ms
  in total).
- **Hypothesis (LOW):** the pose maths repeats for nodes whose animation inputs did not change.
- **Test:** none yet.
- **Status:** Idea.

### R-4: Faster collision scan

- **Goal:** less time in X3Perf's own pair scan, which is most of what is left of the collision pass
  after C-3 (0.6 ms calm, up to 2.5 ms in battle).
- **Hypothesis (MEDIUM):** the compact 20-byte records (1.17.3) suit SIMD: test 4 or 8 pairs at once.
- **Test:** none yet. Would run as a shadow first (same answers as the current scan, counted).
- **Open question:** the two overnight runs disagree on the scan's cost: overnight-1.19.14 1.3 ms
  per frame at 800 objects and 2.1 ms at 1,200-1,500; overnight-1.19.5 about half, with the scan
  logged on only half the frames. Probably a logging difference; to be checked before any number
  is used for R-4.
- **Status:** Idea. Low-medium risk; it can be switched off like the other collision settings.

### R-5: Memory growth in long sessions

- **Goal:** find what accumulates (KI-4: ~1.2 GB more after 17 h; not kept after save and reload).
- **Hypothesis (MEDIUM):** game-side; seen with X3Perf's features on and off.
- **Evidence (overnight-1.19.24, 68.8 h):** calm frame time and walk rose slowly in both A/B phases
  alike (calm by 12-hour block: frame 9.98, 10.25, 10.34, 10.74, 10.71, 10.90 ms; walk 2.73 to
  3.46 ms) while nodes visited and live nodes grew only ~4%. overnight-1.19.23 (18 h) showed no
  drift. Whether this is the game itself (for example memory layout over days) or X3Perf is not
  known; an A/B cannot show it, because both phases drift together.
- **Test:** none yet.
- **Status:** Idea.

## Confirmed (kept)

### C-1: Scene walk: cached active-node walk

- **Goal:** less time in the per-frame scene walk (4.95 ms per frame, X01 home sector).
- **Hypothesis:** most of the ~54,000 nodes do no work in a given frame; walking only the active
  ones, with checks that catch every change, gives the same result.
- **Tests:** 1.2-1.3 exact replacement walker (correct but no faster: E-1); 1.6-1.7.4 shadow cache
  and change hooks until 0 uncovered frames; 1.7.5 cached walk (correct but slower: E-2); 1.7.6
  prefetch; 1.8.1 root filter; 1.9.1-1.9.2 key hints with prefetch (hints alone: E-3); 1.9.8
  loose-list skip; 1.9.9 scene-list skip; 1.10 partial create; 1.12 pending check without the tree
  table.
- **Result:** walk 2.4-2.7 ms (about -48%), ~100-107 fps vs ~85; 17 h overnight with 0 safety
  failures. Decision [0003](docs/decisions/0003-cached-walk.md).
- **Status:** Confirmed.

### C-2: Rotation maths

- **Goal:** cheaper slerp (0x4F2240) in the walk.
- **Hypothesis:** a vectorised version is faster than the game's x87 code, with differences small
  enough not to matter.
- **Tests:** 1.4 lab (5 versions on recorded inputs); 1.5 in game with a compare mode.
- **Result:** ~8x per call alone, walk -12.8%; 0 differences over 1 unit in 4.2 billion checked calls.
  Decision [0004](docs/decisions/0004-fast-rotation-maths.md).
- **Status:** Confirmed.

### C-3: Collision pass: skip certain rejects

- **Goal:** less time in the collision pass 0x45DC90 (16% of a battle frame in 1.13).
- **Hypothesis:** most pairs are certain rejects (too far apart, or ruled out by flags), and the
  lists keep their order during a pass, so the game only needs to see the rest.
- **Tests:** 1.13 measurement; 1.14-1.14.2 shadow pair filter (99.2% certain rejects, 0 unsafe);
  1.15-1.15.3 skipping by following live pointers (X-3); 1.16-1.16.2 order shadow (no removal or
  reorder in ~3.1 billion checks); 1.17-1.17.3 trusted-order skipping with compact records.
- **Result:** 1.18.2 65.7 h run: -33% calm, -45 to -50% at 800-1,500 objects; frame -1.4% calm,
  -5 to -9% at 800-1,500 objects; 0 unsafe. Repeated by the 1.19.5 overnight run. Decision
  [0005](docs/decisions/0005-trusted-order-collision.md).
- **Status:** Confirmed.

### C-4: Controller polling with no controller

- **Goal:** remove the ~0.21 ms per frame the game spends asking XInput about a controller that is
  not there.
- **Hypothesis:** remembering "not connected" for one second gives the same answers.
- **Tests:** 1.18.1 shadow then On; 1.18.2 65 h.
- **Result:** XInput calls 106 -> 1 per second, ~0.2 ms per frame, never wrong. Decision
  [0006](docs/decisions/0006-controller-cache.md).
- **Status:** Confirmed.

### C-5: Shot counter off by default

- **Goal:** no measurement cost in normal play.
- **Result:** 1.19.8; saves up to 0.08 ms per battle frame. The counter is still there with
  `ShotCount=1`.
- **Status:** Confirmed.

### C-6: Walk fallback in big battles

- **Goal:** remove the walk penalty above ~950 objects (R-6), where rebuilding the cache costs more
  than the game's own walk.
- **Hypothesis:** while most recent frames rebuild, running the game's own walk for a while is
  cheaper than rebuilding.
- **Tests:** 1.19.24 short check; overnight-1.19.24 A/B (fallback off / on every 210 s, 67.2 h
  analysed, 403 battles).
- **Result:** battle frame -6.6% to -10% at 1,000+ objects, -2% to -5% at 700-999; calm unchanged
  within 0.3%; safety 0. Narrowly missed: the walk with the fallback is 0.7-2.5% slower than the
  game's own walk, and the fallback starts about once an hour when calm. Kept by the owner.
  Decision [0009](docs/decisions/0009-walk-fallback.md).
- **Status:** Confirmed.

## Rejected

| No. | Idea | Hypothesis | Test | Result | Record |
|---|---|---|---|---|---|
| X-1 | Link-time code generation (`/GL` + `/LTCG`) | Keeps cross-file inlining, so the code can be split into separately compiled files at no cost | 1.19.6, 1.19.7: 4-run A/Bs against 1.19.5 | Calm unchanged; battles at 1,000 objects collision +6%, frame +2.4% to +4.3%. Cause not found | E-12, E-13, decision [0008](docs/decisions/0008-one-compilation-unit.md) |
| X-2 | Keeping the game thread on P-cores | E-cores slow battles | 1.11, "Best performance" power mode | E-core share 44% -> 4%, same work per frame at matched load | E-6 |
| X-3 | Collision skipping by following live pointers | Skipping rejects saves time even while walking the game's lists | 1.15-1.15.3 | Calm slower than the game; battles -5 to -16% only | E-9; superseded by C-3 |
| X-4 | Longer prefetch distance | Prefetching further ahead hides more memory latency | 1.9.7: 3 / 6 / 10 / 16 | No difference; stays 6 | E-5 |
| X-5 | Caching the transform pass | The per-frame transform pass is worth skipping like the walk | 1.9.5: timed | 0.098 ms per frame: not worth it | CHANGELOG 1.9.5 |
| X-6 | Multi-threading the engine | | Not tested | Simulation, traversal and Direct3D share one thread by design, and node state changes during traversal | |
| X-7 | Separate compilation of the main DLL | | Depends on X-1 | Kept as one compilation unit | Decision [0008](docs/decisions/0008-one-compilation-unit.md) |
| X-8 | Skipping EvaluateAssignment preshader runs | Like EvaluatePreShader, many of its runs have unchanged inputs | 1.19.17 (measurement) | 11.0 million runs, none with all inputs unchanged; one caller (CastAssignment); 0.023 ms per frame calm, 0.06 ms in battle | E-14, ROADMAP R-1 step 4 |
| X-9 | Skipping repeated SetMatrix / SetVector values | SetMatrix restamps even an unchanged value, so dropping repeats would let more preshader runs be skipped | 1.19.18 (measurement) | ~70% of sets repeat, but only ~6 preshader runs per frame are changed by repeats alone: 0.007 ms per battle frame | E-15, ROADMAP R-1 step 3 |

## Other work (not performance)

| Item | State |
|---|---|
| Desktop confirmation (i9-13900KS): only one test system so far | Waiting |
| Share package (zip + quickstart) for other testers (requested 2026-12-11) | Waiting for choice of version; planned after 1.19.20. Quickstart: what X3Perf is, back up saves, install and run, the standard test, where the logs are (next to the DLL; nothing is sent), what to send (X3Perf.log, X3Perf-cache.log, CPU-Z memory screenshot), hotkeys, what to do if something goes wrong |
| Outside testers: 2-5 people chosen for different hardware (AMD CPU, desktop graphics card), one stable build, the standard test | Proposed 2026-12-17; their data is reference only (not controlled), mainly for compatibility, safety counters and whether gains hold on other hardware |
| System summary in the logs (1.19.20, fixes 1.19.21 and 1.19.22) | Done: 1.19.22 passed (all values confirmed against Windows; display line states facts only). 1.19.20 and 1.19.21 sealed with their faults recorded |
| Whole-mod gain against the unmodified game: 1.19.23 all-features A/B, short check then overnight (210 s phases), frame time matched by 100-object bins, first 5 s after each switch left out | Done (overnight-1.19.23, 18.4 h, 112 battles): +26% fps calm, +5.3% at 1,000+ objects; the estimate (+11-13%) was too high. Found the walk slower than the game's above ~950 objects (R-6) |
| Logging levels (`Logging=0` none, 1 status and events only, 2 everything) for normal players | Idea (2026-12-17); its own build after 1.19.20 |
| Logs split per session (start time in the name), all logs rolled together every 4 h or at ~10 MB, testers' folders keep the last 10 sessions | Idea (2026-12-17); its own build |
| Choose a licence and publish the repository | Owner's decision |
| Style pass (comments, formatting, names, constants, file split, casts) | Done at 1.19.5 |

## Leads not yet investigated

- Node-registry and render-node caches noted in RELATED.md (unverified for TC).
