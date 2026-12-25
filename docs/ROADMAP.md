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

Full numbers and conditions: [CHANGELOG.md](../CHANGELOG.md). Summary of results:
[PERFORMANCE.md](PERFORMANCE.md). Failed approaches in detail: [docs/experiments](experiments/README.md).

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
| R-6 | Cache rebuilds in battle | **Active** (step 1b kept as C-6; step 2a confirmed by overnight-1.19.26; step 2b first half confirmed by overnight-1.19.29 (incremental root order: 99.69% exact at 800+ objects, 0.23 ms); preparation confirmed by overnight-1.19.30 (patched walk estimated 2.9 ms against 7.8 ms); builder for step 2b second half confirmed by 1.19.31 (patched walk 41% of the full walk, relevant set always complete, misses 0.008% and all caught by the watch list); next, 1.19.32: patched frames live) | |
| R-1 | D3DX effect work in battle | Steps done; one idea left (step 5) | Lookup cache ~0.07-0.08 ms; preshader skip: battle frame -1.9% (-0.35 ms) overnight |
| R-2 | Game function 0x4B1370 | Idea | |
| R-3 | Pose code in the cached walk | Idea | |
| R-4 | Faster collision scan (SIMD over the compact records) | Idea | |
| R-5 | Memory growth in long sessions (KI-4) | Idea | |
| R-7 | Direct3D 9 on Vulkan (DXVK, an outside layer) | Next (after overnight-1.19.26) | |
| P-1 | Frame map (timers at each stage of the game's frame) and a fresh hot-function profile; decides the order of R-8 to R-15 | Next (after overnight-1.19.26) | |
| R-8 | Game script engine (KC virtual machine) in battle | Idea | |
| R-9 | Redundant Direct3D 9 state changes | Idea | |
| R-10 | Memory allocation (and its link to R-5) | Idea | |
| R-11 | Projectiles and explosion effects in battle | Idea | |
| R-12 | Out-of-sector simulation | Idea | |
| R-13 | Long frames over 200 ms (KI-3) | Idea | |
| R-14 | Loading times (save load, sector change) | Idea | |
| R-15 | Frame limiter and timer resolution | Idea | |
| R-16 | Memory: address space (4 GB ceiling) and growth in long sessions | Idea (step 1 rides with P-1) | |
| S-1 | Analysis scripts in the repository | Next (high priority) | |
| S-2 | Crash report (minidump) from X3Perf | Idea (before outside testers) | |
| S-3 | Load automatically without the injector (loader DLL) | Idea | |
| S-4 | Albion Prelude and Farnham's Legacy | Idea | |
| S-5 | Smoothness: 1% and 0.1% lows | Step 1 done (battle dips worse with X3Perf; R-6 should fix); step 2 next to 1.19.32 (1.19.31 sealed) | |
| S-6 | Laptop clock speed and throttling in the logs | Idea | |
| S-7 | SETA (time acceleration) test | Idea | |
| S-8 | End-to-end same-game check (save comparison) | Idea | |
| S-9 | Compatibility with popular mods | Idea | |
| S-10 | Graphics card busy time beside the frame timing | Idea (after 1.19.31's overnight run, now done: due beside 1.19.32) | |
| S-11 | One X3Perf.dll for both the Steam and the GOG X3TC.exe | Planned (owner's decision 2026-12-24; after the patched-cache work settles) | |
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
| 1b. Fall back to the game's walk while rebuilds dominate | Built in 1.19.24. While most recent frames rebuild (e.g. over half of the last second's frames), run the game's own walk without the census for a while, then try the cache again. Removes the walk penalty above ~950 objects; a stopgap until step 2 | Battle walk at 1,000+ objects no slower than the game's (A/B matched by object count), safety 0 | Walk still slower than the game's, or calm frames lose the cache | overnight-1.19.24 (67.2 h analysed, 403 battles): battle frame -6.6% to -10% at 1,000+ objects, -2% to -5% at 700-999; calm unchanged within 0.3%; safety 0. Walk with the fallback 0.7-2.5% slower than the game's own walk in the same run (17-28% slower without it): narrowly misses "no slower". About 70 fallback starts in 67 calm hours (0.09% of calm frames), plus starts during each battle's clean-up | **Confirmed (C-6)**: kept on by default by the owner on 2026-12-21 with the two narrow misses recorded; decision [0009](decisions/0009-walk-fallback.md) |
| 2. Apply new objects and destroys to the cache (shadow first) | 1.19.25 (measurement only): on each rebuild frame with a valid cache, re-walk without running anything only the roots that recorded changes touched (new nodes, destroys, attaches, animation starts, root-list sorts), keep every other root's cached nodes, and compare with the full walk (per root, order of cached roots, place of new roots); time the prediction. Short check, then an overnight run with the walk fallback off in that folder's ini | At 800+ objects at least 50% of rebuild frames predicted exactly (frames not compared count as not exact) and the prediction costs at most 1.5 ms per frame: build step 2b (use the patched cache) | Under 25% exact at 800+ objects, or the prediction costs 3 ms or more: drop this approach (the walk fallback stays) | overnight-1.19.25 (13.2 h, 79 battles): 39.7% of 156,511 rebuild frames exact at 800+ objects; prediction 0.175 ms (full walk 7.35 ms). Nodes predicted for a root never wrong (0 of 299,653 frames); every miss in the root lists: a new root not listed yet (84,181 frames) or the cached roots' order changed (114,497). Fixing both would leave ~99.8% exact | **Between the conditions**: content prediction confirmed; next step 2a, the same shadow taking root membership and order from the root lists, timed |
| 2a. Root membership and order from the root lists (shadow) | 1.19.26: as 1.19.25, but the prediction also reads the root lists to drop predicted roots that are not listed and to take the cached roots' order from the lists; the list read is timed with the prediction | At 800+ objects at least 50% exact (as step 2) and prediction plus list read at most 1.5 ms: build step 2b | Under 25% exact or 3 ms or more: drop | Short check (1.19.26, one battle): 99.8% exact at 800+ objects; cost ~1.40 ms. overnight-1.19.26, two runs (run 2 in 'overnight-1.19.26 - Automatic off', 13.8 h, 87 battles: 99.75% of 169,888 rebuild frames exact at 800+ objects, cost 0.12 ms nodes + 1.34 ms list read = 1.46 ms; run 1, 10.8 h with the hot-vehicle window left out: 99.74%, 1.49 ms). Safety 0 in both. The list read (~110 ns per listed root, ~12,100 roots) is 90% of the cost and rises ~0.05 ms over a night (R-5-like drift) | **CONFIRMED (2026-12-23)**: build step 2b, with a cheaper list read (only lists whose order can have changed) so the cost stays clear of 1.5 ms |
| 2b, first half. Root order without reading the lists (shadow) | 1.19.29: as 1.19.26, plus the same order from the cached order and the touched roots' list links (lists a sort changed read in full), checked against the full read and the walk, timed apart | At 800+ objects at most 0.5 points below the full read's exact share, list membership disagreements 0, prediction cost at most 0.5 ms: step 2b, second half | More than 5 points below, or the incremental order 1.0 ms or more: step 2b with the full read | overnight-1.19.29 (16.2 h, 192,104 rebuild frames at 800+): 99.69% exact against 99.74% for the full read, membership disagreements 0, cost 0.143 + 0.086 = 0.23 ms (full read 1.373 ms and rising over the night; incremental flat); safety 0 | **Confirmed** 2026-12-24 |
| 2b, second half, preparation (shadow) | 1.19.30: a live patched frame would walk the touched roots, replay the untouched cached roots and skip the rest, so the shadow logs every root that did work but was neither touched nor cached (PATCH-MISSING) and times the full walk by kind of root. Short check, then a run (one hour, at the owner's request, with written rules for whether an hour is enough) | Every missing root of a cause that can be recorded or detected cheaply, and the estimated patched walk at most half the full walk at 800+ objects: build the live version | Missing roots with no visible cause, or a saving under 1 ms per rebuild frame | overnight-1.19.30 (85.9 min, 20,352 rebuild frames at 800+): estimated patched walk 2.92 ms against 7.83 ms (37%), saving 4.9 ms; 22 missing roots, one kind (six long-lived roots in the player's sector restarting work by themselves; detectable, trigger not found); safety 0 | **Confirmed** 2026-12-24 ("explained" met by kind, not by cause; recorded) |
| 2b, second half. Use the patched cache | First 1.19.31 (owner's choice, 2026-12-24): the patched-cache builder in shadow: on each compared rebuild frame, the cache a live patched frame would leave (touched and watched roots walked, other cached roots replayed, the rest skipped) and its relevant set, built and timed, then compared with the full rebuild (pc_ columns). Then 1.19.32: live, the full walk kept as the check every SafetyEvery frames | 1.19.31: no relevant-set or replayed-root mismatch at 800+ objects, misses at most 0.1% of compared rebuild frames after 10 minutes, builder at most 1.0 ms, estimate at most half the full walk: build 1.19.32 | Estimate over half the full walk, or misses the watch list cannot catch (a mismatch first means fix and retest) | 1.19.31 (10.96 h, sealed 2026-12-24): at 800+ objects 97,484 compared frames, relevant-set and replayed-root mismatches 0, misses 0.008% (66 over the run, each a first sighting then watched), builder 0.56 ms, estimate 3.41 vs 8.32 ms (41.1%), safety 0. Confirmed | Builder confirmed; next 1.19.32 (live) |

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

### R-7: Direct3D 9 on Vulkan (DXVK)

- **Goal:** less graphics-driver time per frame. Measured as frame time matched by object count
  (calm, and battle bins of 100 objects), with X3Perf's own counters for the parts it times.
- **Background:** the game draws through Direct3D 9. DXVK is a free open-source replacement
  `d3d9.dll` (its 32-bit build) that translates Direct3D 9 to Vulkan; it is dropped into the game
  folder, and nothing in the game or in X3Perf changes. X3Perf hooks the game's code and D3DX
  (which sits above `d3d9.dll`), not Direct3D itself, so the two should work together; test 1
  checks that. Raised by the owner on 2026-12-22 (speed only; visual changes are out of scope).
- **Hypothesis (LOW):** the driver and Direct3D 9 take about 0.40 ms per calm frame and 1.28 ms per
  battle frame on the laptop (1.18 profile), plus ~0.44 ms of driver waiting calm. Only that part
  can change, and translation costs time too, so the result could be a small gain or a small loss
  on the laptop's Intel graphics; it could differ on the desktop. Known side effect: short
  stutters the first time each shader is seen, until DXVK's cache has it.
- **Test 1 (short):** X3Perf 1.19.27, the standard test (calm, then `x3perf.3mindelay.battle`),
  once without and once with DXVK's `d3d9.dll` in the game folder, back to back on the same save
  (A, B, B, A if time allows). Check that DXVK is active (its log file or on-screen overlay) and
  record its version. Outside data (DXVK's own claims, other players' reports) is reference only.
  - **Go on to test 2 if:** X3Perf injects and reports "ready", safety failures 0, D3DX cache 0
    mismatches, skip 0 differences, no crash, and battle frames no slower.
  - **Drop it if:** X3Perf does not work with it, any safety counter is not 0, a crash, or battle
    frames more than 3% slower.
  - **Also record:** the game's address space with and without DXVK (R-16); drop it if DXVK brings
    the largest free block below 256 MB.
- **Test 2 (overnight):** the 16-hour battle loop with DXVK, compared with a matched run without
  it (or the latest overnight of the same build), frame time matched by 100-object bins, the
  first 30 minutes left out (shader cache filling).
  - **Keep (recommend it) if:** battle frames at least 3% faster at 800+ objects, calm no slower,
    safety 0, no crash.
  - **Drop it if:** slower anywhere by more than 1%, or any safety or stability problem.
- **If kept:** a recommendation in QUICKSTART.txt and the README ("optional: add DXVK"), with the
  tested DXVK version; X3Perf's release zip does not include it (its own licence and project).
- **Status:** Next (after overnight-1.19.26, so the two runs do not overlap).

### P-1: Frame map and fresh hot-function profile

- **Goal:** know where every millisecond of the game's frame goes now (the game's own code was
  about 5.9 ms of a calm frame and 11.2 ms of a battle frame in the 1.18 profile, before most
  current features), so the next lines of work are chosen by measurement, including ones nobody
  has thought of yet. Added 2026-12-22 with R-8 to R-15, whose order this decides.
- **Step 1a, frame map (read):** trace the game's main loop in the Ghidra project from the start of
  a frame to Present, and name its stages in order (expected, to be confirmed: input; script engine
  and AI; universe and sector update; physics and collision; scene walk; building the draw list;
  drawing; Present). Each stage's entry and exit address, and how often it runs per frame, go into
  ARCHITECTURE.md. **Done 2026-12-22 (read):** 16 stages, each a direct call from the frame loop
  in 0x404800, so each can be timed by redirecting that call; the script engine (KC virtual
  machine) and an automatic detail control that lowers the detail level when frames are slow were
  found among them. Map and open points: ARCHITECTURE.md, "The game's frame loop".
- **Step 1b, frame map (measure):** a measurement build (from the base, one change) with a timer at
  each stage boundary (read-only hooks: the game runs exactly as before). Per stage: ms per frame,
  calls per frame; logged per second like the other columns, totals every 60 s. Standard test (calm,
  then a battle with 1,000+ objects).
  - **Pass (the map is usable) if:** the stage times add up to the measured frame time within 5%
    calm and in battle (anything left over is shown as "unmapped"), the build's own cost is under
    0.1 ms per frame (measured by switching the timers off with a shortcut), and safety stays 0.
  - **Fail if:** more than 10% of the frame stays unmapped, or the timers cost more than 0.2 ms
    per frame: then find the missing stage or make the timers cheaper before using any number.
- **Step 2, hot-function profile:** the same build with `Profile=1` (X3Perf-profile.log, every
  30 s); addresses mapped to functions with Ghidra; each hot function placed in its stage; calm and
  battle (1,000+ objects) ranked apart; the sampler's own cost noted (profiles are a guide, not a
  measure: TESTING.md).
- **Result wanted:** a table of stages with ms per frame calm and in battle, the top 20 game
  functions with their stage and roadmap item (R-2, R-3, R-8 to R-15, or new), and the order of the
  next lines of work. No confirm / reject for steps 1a and 2: measurements.
- **Status:** Next (after overnight-1.19.26).

### R-8: Game script engine (KC virtual machine)

- **Goal:** less time in the interpreter that runs the game's logic and ship AI (KC bytecode in
  x3story; MSCI scripts such as the fight commands run on it too).
- **Hypothesis (MEDIUM):** big battles mean dozens of ships running fight scripts every frame; if
  the interpreter's dispatch or a few of its built-in functions are hot, they could be made faster
  with the same results. The x3kc tools decompile the scripts and emulate the interpreter, so
  candidates can be checked off line first.
- **Test (first):** P-1 shows the interpreter's share. If it is at least 0.5 ms per battle frame,
  a measurement build counts instructions and built-in calls per frame by opcode.
  - **Confirm (go on to a shadow build) if:** one opcode group or built-in function takes at least
    0.2 ms per battle frame and has a plain faster form.
  - **Reject if:** under 0.3 ms per battle frame in total, or the time is spread thinly.
- **Status:** Idea.

### R-9: Redundant Direct3D 9 state changes

- **Goal:** fewer driver calls per frame (the driver and Direct3D 9: ~0.40 ms calm, ~1.28 ms in
  battle in the 1.18 profile). Pairs with R-7, which works on the same part.
- **Hypothesis (MEDIUM):** like many games of its time, X3TC sets the same render states, textures,
  sampler states and stream sources again before each draw; dropping a call that repeats the
  current value gives the same picture with less driver work.
- **Test (first):** measurement build wrapping the Direct3D 9 device's state methods; counts calls
  and repeats of the current value per frame, and the time spent in them.
  - **Confirm (build a filter with a check) if:** repeats are at least 30% of state calls and the
    time in repeated calls is at least 0.1 ms per battle frame.
  - **Reject if:** repeats under 10% of calls, or under 0.05 ms per battle frame.
- **Open question:** D3DX effects set state through the device too (state manager); the filter
  must see those calls as well, and the D3DX lookup cache and preshader skip must stay exact.
- **Status:** Idea.

### R-10: Memory allocation

- **Goal:** less time in the game's memory allocation and freeing, and an answer for part of R-5.
- **Hypothesis (LOW-MEDIUM):** battles create and destroy many objects (new objects and destroys
  cause 99.8% of cache rebuilds: 1.19.19). If the allocator is slow, that costs time per frame; if
  it scatters memory over days, every walk gets slower, which would fit R-5's drift (seen in both
  A/B phases alike).
- **Test (first):** P-1 shows allocator time. A measurement build counts allocations and frees per
  frame by size, with time; for R-5, the same counters over an overnight run.
  - **Confirm (look for a faster allocator path with the same behaviour) if:** at least 0.2 ms per
    battle frame in allocation and freeing.
  - **Reject if:** under 0.1 ms per battle frame, and no growth in allocation cost over the night.
- **Status:** Idea.

### R-11: Projectiles and explosion effects

- **Goal:** less game time updating shots, explosions and other effects in battle.
- **Hypothesis (LOW until profiled):** battle cost grows with shots and effects; X3Perf already
  counts shots (shot counter, off by default: C-5).
- **Test (first):** P-1, then if the update code is at least 0.5 ms per battle frame, a
  measurement build counting live shots and effects per frame and the time per item.
  - **Confirm if:** a per-item step repeats work whose inputs did not change, worth at least
    0.2 ms per battle frame.
  - **Reject if:** under 0.3 ms per battle frame in total.
- **Status:** Idea.

### R-12: Out-of-sector simulation

- **Goal:** less time simulating the rest of the universe (fleets, trade, fights in other sectors).
- **Hypothesis (LOW):** in a late-game save this is a steady cost on every frame, calm included.
- **Test (first):** P-1 shows the share of the universe update; then a count of objects and
  out-of-sector fights updated per frame.
  - **Confirm if:** at least 0.3 ms per calm frame, with work repeated for unchanged objects.
  - **Reject if:** under 0.2 ms per calm frame.
- **Status:** Idea.

### R-13: Long frames over 200 ms (KI-3)

- **Goal:** fewer or shorter hitches (about one second in 600 is a frame over 200 ms; equal with
  X3Perf's features on or off).
- **Hypothesis (MEDIUM that the cause can be found):** a periodic job (autosave, file reads,
  a list rebuild) or a system event.
- **Test (first):** log each frame over 100 ms with what the game was doing (a profiler snapshot
  of that frame, file reads, autosave flag) over an overnight run.
  - **Confirm (work on the cause) if:** at least half of the long frames share one cause in the
    game's code.
  - **Reject (outside our control) if:** they line up with system activity rather than game code.
- **Status:** Idea.

### R-14: Loading times

- **Goal:** shorter save loads and sector changes (not frame rate, but felt by players).
- **Hypothesis (LOW-MEDIUM):** saves are gzip files (~14 MB, ~70 MB unpacked); decompression and
  rebuilding the universe may have a slow step.
- **Test (first):** time a save load and a few sector changes, split into decompression, reading
  and setup (profiler during the load).
  - **Confirm if:** one step takes at least 30% of the load and has a known faster form.
  - **Reject if:** the time is spread evenly or bound by the disk.
- **Status:** Idea.

### R-15: Frame limiter and timer resolution

- **Goal:** no time lost between frames.
- **Hypothesis (LOW):** the way the game waits (Sleep granularity, timer resolution, its own frame
  cap) may add delay when the frame is already late.
- **Test (first):** read the game's frame loop (Ghidra) and log the wait time per frame.
  - **Confirm if:** at least 0.2 ms per frame waited while frames are slower than the cap.
  - **Reject if:** no waiting when frames are slow.
- **Status:** Idea. Cheap to check.

### R-16: Memory (address space and growth)

- **Goal:** know how close the game runs to its address-space ceiling and what grows in long
  sessions, so that long or heavily modded sessions do not run out of memory, and any slowdown that
  comes from memory is found. Added 2026-12-22 (owner).
- **Background:** X3TC.exe is a 32-bit program marked large-address-aware (checked in its header
  2026-12-22), so on 64-bit Windows it can use up to 4 GB of address space, however much RAM the
  machine has. KI-4: about 1.2 GB more after 17 hours, gone after save and reload. The amount of
  RAM used costs no speed by itself on a machine with RAM to spare; the ceiling and memory growth
  are what matter. Moving the game's memory out of RAM ("RAM cleaner" tools, page-file trimming) is
  not a remedy: it makes the game slower on any drive (each page brought back costs microseconds,
  against ~0.1 us for RAM) and frees no address space.
- **Hypothesis (MEDIUM):** game objects or caches accumulate during a session and are freed only on
  reload; the growth may also scatter memory and add to the slow drift (R-5).
- **Step 1, measure (cheap; in the P-1 build):** four X3Perf.log columns per second: the game's
  private memory, working set, address space used, and the largest free block of address space;
  plus X3Perf's own memory once at start and in the 60-second totals.
  - **Result wanted:** the peak address space in a battle and its growth per hour over an overnight
    run; X3Perf's own share. No confirm / reject: a measurement.
  - **Go on to step 2 if:** address space grows by more than 50 MB per hour, or the largest free
    block falls below 256 MB at any time.
- **Step 2, find what accumulates:** count the game's allocations and frees by size and by caller
  over an overnight run (with R-10's counters), and compare memory before and after a save / reload.
  - **Confirm (work on a fix) if:** one size class or caller accounts for at least half of the growth.
  - **Reject (record as game-side, outside our control) if:** the growth is spread with no clear
    source.
- **Also:** R-7's tests record address space with and without DXVK (Direct3D 9 games keep
  system-memory copies of their textures; DXVK manages memory differently and can use more address
  space in a 32-bit game).
- **Status:** Idea (step 1 rides with P-1).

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
  failures. Decision [0003](decisions/0003-cached-walk.md).
- **Status:** Confirmed.

### C-2: Rotation maths

- **Goal:** cheaper slerp (0x4F2240) in the walk.
- **Hypothesis:** a vectorised version is faster than the game's x87 code, with differences small
  enough not to matter.
- **Tests:** 1.4 lab (5 versions on recorded inputs); 1.5 in game with a compare mode.
- **Result:** ~8x per call alone, walk -12.8%; 0 differences over 1 unit in 4.2 billion checked calls.
  Decision [0004](decisions/0004-fast-rotation-maths.md).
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
  [0005](decisions/0005-trusted-order-collision.md).
- **Status:** Confirmed.

### C-4: Controller polling with no controller

- **Goal:** remove the ~0.21 ms per frame the game spends asking XInput about a controller that is
  not there.
- **Hypothesis:** remembering "not connected" for one second gives the same answers.
- **Tests:** 1.18.1 shadow then On; 1.18.2 65 h.
- **Result:** XInput calls 106 -> 1 per second, ~0.2 ms per frame, never wrong. Decision
  [0006](decisions/0006-controller-cache.md).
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
  Decision [0009](decisions/0009-walk-fallback.md).
- **Status:** Confirmed.

## Rejected

| No. | Idea | Hypothesis | Test | Result | Record |
|---|---|---|---|---|---|
| X-1 | Link-time code generation (`/GL` + `/LTCG`) | Keeps cross-file inlining, so the code can be split into separately compiled files at no cost | 1.19.6, 1.19.7: 4-run A/Bs against 1.19.5 | Calm unchanged; battles at 1,000 objects collision +6%, frame +2.4% to +4.3%. Cause not found | E-12, E-13, decision [0008](decisions/0008-one-compilation-unit.md) |
| X-2 | Keeping the game thread on P-cores | E-cores slow battles | 1.11, "Best performance" power mode | E-core share 44% -> 4%, same work per frame at matched load | E-6 |
| X-3 | Collision skipping by following live pointers | Skipping rejects saves time even while walking the game's lists | 1.15-1.15.3 | Calm slower than the game; battles -5 to -16% only | E-9; superseded by C-3 |
| X-4 | Longer prefetch distance | Prefetching further ahead hides more memory latency | 1.9.7: 3 / 6 / 10 / 16 | No difference; stays 6 | E-5 |
| X-5 | Caching the transform pass | The per-frame transform pass is worth skipping like the walk | 1.9.5: timed | 0.098 ms per frame: not worth it | CHANGELOG 1.9.5 |
| X-6 | Multi-threading the engine | | Not tested | Simulation, traversal and Direct3D share one thread by design, and node state changes during traversal | |
| X-7 | Separate compilation of the main DLL | | Depends on X-1 | Kept as one compilation unit | Decision [0008](decisions/0008-one-compilation-unit.md) |
| X-8 | Skipping EvaluateAssignment preshader runs | Like EvaluatePreShader, many of its runs have unchanged inputs | 1.19.17 (measurement) | 11.0 million runs, none with all inputs unchanged; one caller (CastAssignment); 0.023 ms per frame calm, 0.06 ms in battle | E-14, ROADMAP R-1 step 4 |
| X-9 | Skipping repeated SetMatrix / SetVector values | SetMatrix restamps even an unchanged value, so dropping repeats would let more preshader runs be skipped | 1.19.18 (measurement) | ~70% of sets repeat, but only ~6 preshader runs per frame are changed by repeats alone: 0.007 ms per battle frame | E-15, ROADMAP R-1 step 3 |

## Supporting work (added 2026-12-22)

Work that makes the results trustworthy and X3Perf usable by others. Same format: goal, first step,
and the condition that decides it. Suggested order: S-1, then S-2 (before outside testers), then S-4
or S-3.

### S-1: Analysis scripts in the repository (high priority)

- **Goal:** every published number can be re-run by anyone from the logs. Today the analysis scripts
  (overnight analysis, A/B matched by object count, exact-prediction rates, chart maker) live only in
  Claude's temporary workspace: not in the project folder, not backed up.
- **Step:** a `scripts/analysis/` folder (Python, standard library only) with one script per
  analysis and a README saying which result each reproduces; the chart maker already in docs/images
  moves there or is linked.
- **Done when:** rerunning the scripts on a sealed folder's logs reproduces its CHANGELOG numbers
  (checked on overnight-1.19.24 and 1.19.26).

### S-2: Crash report from X3Perf (before outside testers)

- **Goal:** a crash leaves what is needed to find its cause.
- **Step:** an unhandled-exception handler that writes a minidump (`MiniDumpWriteDump`) and the last
  60 seconds of log lines next to the DLL, and names in X3Perf.log the module and address of the
  crash, and whether it was inside X3Perf's code.
- **Pass if:** a deliberate test crash (a debug hotkey, compiled only in test builds) produces a
  dump that opens in a debugger at the right place; no change in frame time; the game's own crash
  handling (the Windows crash report) still happens.

### S-3: Load automatically, without the injector

- **Goal:** players start the game as usual and X3Perf loads by itself; fewer antivirus warnings
  (the injector's remote-thread loading is what security tools flag).
- **Step:** a small loader DLL placed in the game folder under the name of a system DLL the game
  imports (for example `dinput8.dll`; not `d3d9.dll`, which R-7's DXVK would need) that forwards
  every call to the real one and loads X3Perf.dll. Player-build option; the injector stays for
  testing.
- **Pass if:** the game starts and runs normally with it, X3Perf reports "ready" with the same
  checks as with the injector, removing the file restores the plain game, and it works with DXVK
  present.

### S-4: Albion Prelude and Farnham's Legacy

- **Goal:** X3Perf for the AP executable (and the community Farnham's Legacy, which runs on it), so
  more players can use it.
- **Step 1:** compare X3AP.exe with X3TC.exe (sections, the functions in GAME_FUNCTIONS.md, by byte
  patterns). Outside data (for example x3kc's AP names) is reference only.
- **Then:** if the code matches at other addresses, one address set per executable, chosen by the
  executable's hash; features whose code differs stay off there. Tested like any build: short check,
  then an overnight run on AP.
- **Evidence so far (2026-12-24, outside notes only):** AP's functions sit at addresses shifted
  smoothly from TC's (same code, recompiled); FL has the same functions in another layout
  (RELATED.md, "How the three games' code relates").
- **Status:** Idea; needs the owner's AP install to test on.

### S-5: Smoothness: 1% and 0.1% lows

- **Goal:** report what players feel, not only averages: the slowest frames, as 1% low and 0.1% low
  fps (the average frame rate of the slowest 1% and 0.1% of frames), beside the 95th, 99th and
  99.9th percentile frame times and the count of frames over 50 / 100 / 200 ms per hour.
- **Step 1, done (2026-12-24):** a rough look from the existing logs, using the slowest frame of
  each second (PERFORMANCE.md, "Smoothness"). Result: calm, X3Perf does not make the dips worse;
  in battles (1.19.23 settings) the slowest frame per second is 25-27% slower on the laptop and
  37-43% slower on the desktop than with the game's own code, although the average is better. The
  cause is uneven frames: cache rebuild frames cost more than the game's own walk (R-6). The walk
  fallback (1.19.24) makes those dips 5-6% smaller. This makes R-6's patched cache a smoothness
  fix as well as a speed-up.
- **Step 2:** a measurement build adds a frame-time histogram per second (a few buckets) to
  X3Perf.log, so that the analysis (S-1) can give true 1% and 0.1% lows per object-count bin and
  per A/B phase; the charts get a lows view. After 1.19.31's overnight run, alongside S-10.
- **Done when:** the next overnight is reported with 1% and 0.1% lows beside the averages, and the
  patched cache (R-6) is judged on its lows as well as its averages.

### S-6: Laptop clock speed and throttling

- **Goal:** know whether the machine changes speed during a run (a 15 W laptop chip lowers its clock
  with heat and power limits), so that drift and A/B differences are not mistaken for X3Perf effects.
- **Step:** log the game thread's CPU frequency each second (from the time-stamp and performance
  counters, or Windows' processor information), and the temperature where Windows exposes it.
  Also log, once a second, whether the laptop is on mains or battery (`GetSystemPowerStatus`):
  on 2026-12-22 a run slowed by up to 75% while the laptop was on battery in a hot vehicle, even
  with the Windows power mode set to best performance (overnight-1.19.26, about 15:40-16:30).
- **Use:** overnight comparisons are matched by clock speed as well as object count; R-5's drift is
  checked against it.

### S-7: SETA (time acceleration)

- **Goal:** know whether X3Perf's gains hold under SETA, which players use a lot and which makes the
  game simulate several times more per frame (universe, scripts, collisions).
- **Step:** the standard test with SETA held on during the battle, X3Perf features on and off
  (switched by shortcut, matched by object count). TESTING.md's "no SETA" rule stays for the
  normal tests.
- **Result wanted:** frame time with and without X3Perf under SETA, calm and in battle. No confirm /
  reject: a measurement that tells whether a SETA-specific line of work is needed.

### S-8: End-to-end "same game" check

- **Goal:** the strongest evidence that the game behaves exactly as before: the same scripted session
  with and without X3Perf gives the same game state.
- **Step 1:** learn the baseline: two runs *without* X3Perf from the same save, same script, saved at
  the same game time, compared field by field (the saves are gzip XML-like data; x3kc can read
  them). Timing alone may make them differ.
- **Step 2:** if two plain runs match (or differ only in known timing fields), compare a run with
  X3Perf against them.
  - **Pass if:** the X3Perf run differs no more than two plain runs differ from each other.
  - **Investigate if:** it differs in a field the plain runs agree on.

### S-9: Compatibility with popular mods

- **Goal:** know whether X3Perf works and helps with the mods many players use (XRM, Litcube's
  Universe, the bonus pack).
- **Step:** with the outside testers (and the owner if wanted), the standard test with each mod: does
  X3Perf install (byte checks), are the safety counters 0, and how much does it gain.
- **Result wanted:** a compatibility table in COMPATIBILITY.md. X3Perf's byte checks already keep a
  changed executable safe; mods mostly change scripts and data, so the question is the gain, not
  safety.

### S-11: One X3Perf.dll for both the Steam and the GOG X3TC.exe

- **Goal:** one download that works on both releases of X3: Terran Conflict 3.4, so players never
  have to pick a version (owner's decision 2026-12-24).
- **Background:** 1.19.28-GOG (sealed 2026-12-24) showed the GOG executable is the same code at
  other addresses: every feature installed and ran with 0 safety failures on the desktop after only
  the addresses and patch-site signatures were moved (RELATED.md, "GOG executables"). Its desktop
  overnight run (1.19.28-GOG-Overnight) is the evidence for the GOG side.
- **Hypothesis:** selecting one of two address tables at start-up, by which executable's signatures
  match, works on both with no other change.
- **Test (one change, its own build):** the build carries the Steam and the GOG tables (generated
  and checked against both executables by the mapping scripts used for 1.19.28-GOG) and logs which
  one it chose; a short check and an overnight run on each release (Steam on the laptop, GOG on the
  desktop), all safety counters 0, every feature installed on both.
- **Release:** no separate GOG download before this build; GOG test builds stay in their own
  folders until then. With it, the release zip, README and QUICKSTART say "Steam or GOG".
- **Status:** planned; after the patched-cache work (R-6 step 2b) settles.

### S-10: Graphics card busy time beside the frame timing

- **Goal:** show where X3Perf helps on each computer by splitting frame time into CPU time and
  graphics card time, so that a smaller gain on fast hardware can be explained (the desktop gains
  +37% fps calm but +12 to +13% in battles) instead of guessed from the time spent in Present.
- **Hypothesis:** the desktop (RTX 3090 Ti) is CPU-bound calm and in battles, so its smaller battle
  gain comes from the CPU work X3Perf does not touch yet, not from the graphics card; the laptop
  (Iris Xe) is closer to graphics-bound when calm.
- **Test 1 (no code change):** on the desktop, X01 and the 3-minute battle script once with X3Perf
  and once without, recorded with Intel PresentMon 2 (graphics card busy and CPU busy per frame).
  Written before: if graphics card busy is under 80% of frame time in battles in both runs, the
  desktop is CPU-bound there and Test 2 is optional; if it is 80% or more, Test 2 is worth building
  so that testers' logs carry it.
- **Test 2 (measurement build, one change):** Direct3D 9 timestamp queries (D3DQUERYTYPE_TIMESTAMP,
  TIMESTAMPDISJOINT, TIMESTAMPFREQ) at the start and end of each frame's drawing, read a few frames
  later and never waited on; frames with a clock change are dropped; "unsupported" logged if the
  driver has no timestamp queries. New columns gpu_ms_avg, gpu_ms_max, gpu_bound_frames. The
  measured value is start-to-end time, an upper bound on busy time. Its own cost is measured like any
  other feature (on and off by A/B).
- **Result:** (after the tests) a section per computer in PERFORMANCE.md: CPU and graphics card
  time per frame, calm and in battle, with and without X3Perf.
- **Status:** idea (2026-12-24); after 1.19.31's overnight run, not before (R-6 first).

## Other work (not performance)

| Item | State |
|---|---|
| Desktop confirmation (i9-13900KS) | Done 2026-12-23: desktop-overnight-1.19.23 (13.8 h whole-mod A/B: +37% fps calm, +13% at 1,000+ objects, safety 0) and 1.19.27 short checks. Walk fallback A/B on the desktop done 2026-12-24 (overnight-1.19.24-desktop, 16.3 h: -4 to -6% battle frame time from 1,000 objects, calm unchanged, safety 0; in the chart) |
| Share package (zip + quickstart) for other testers (requested 2026-12-11) | Done 2026-12-22: 1.19.27 on GitHub Releases (X3Perf-1.19.27.zip with QUICKSTART.txt) plus X3Perf-test-environment.zip (the benchmark saves and test scripts) |
| Outside testers: 2-5 people chosen for different hardware (AMD CPU, desktop graphics card), one stable build, the standard test | Proposed 2026-12-17; their data is reference only (not controlled), mainly for compatibility, safety counters and whether gains hold on other hardware |
| System summary in the logs (1.19.20, fixes 1.19.21 and 1.19.22) | Done: 1.19.22 passed (all values confirmed against Windows; display line states facts only). 1.19.20 and 1.19.21 sealed with their faults recorded |
| Whole-mod gain against the unmodified game: 1.19.23 all-features A/B, short check then overnight (210 s phases), frame time matched by 100-object bins, first 5 s after each switch left out | Done (overnight-1.19.23, 18.4 h, 112 battles): +26% fps calm, +5.3% at 1,000+ objects; the estimate (+11-13%) was too high. Found the walk slower than the game's above ~950 objects (R-6) |
| Logging levels (`Logging=0` none, 1 status and events only, 2 everything) for normal players | Idea (2026-12-17); its own build after 1.19.20 |
| Logs split per session (start time in the name), all logs rolled together every 4 h or at ~10 MB, testers' folders keep the last 10 sessions | Idea (2026-12-17); its own build |
| Raise the confidence of GAME_FUNCTIONS.md entries (low priority): of ~96 entries, ~27 are MEDIUM and ~10 LOW. Each is moved up only by evidence: a timer, counter or logged value in a build that is being made anyway (for example the P-1 frame-map timers confirm the stage names), a shadow check, or a logged field value that matches the meaning given. Never by reading alone; a reading that turns out wrong is corrected, with the old name noted in the row. Done opportunistically: no build of its own unless an entry blocks other work. Also: cross-check the entries against X3 Engine Reconstruction (https://github.com/pakompom/X3-reconstruction; its TC addresses are for the same executable) and use its names as hints for what to test; first candidate 0x4D1C70 (ours: PauseTiming; theirs: the game-clock update) | Idea (2026-12-22, owner); low priority. 2026-12-23: external references section added to GAME_FUNCTIONS.md |
| Script time in battles: x3rw (dimosus, AP/FL) reports that indexing which Mission Director cues name an object, and skipping cue branches with nothing to do, in the vanilla order, made big fights cost much less script time (RELATED.md). For TC: first measure the script engine's share of battle frames (P-1 frame map, stage of the KC VM 0x4A2D30); only if it is large, look for the same kind of search in TC's director | Idea (2026-12-23); after P-1 |
| Same-save comparison with X3 Engine Rewrite (x3rw, which runs TC 3.4 since 2026-12-12): on the desktop (the only machine here with a DirectX 12 Ultimate GPU), X01 and the battle script with stock TC, TC + X3Perf and x3rw, frame times from PresentMon for all three (RELATED.md) | Idea (2026-12-24); for the record, not a goal of X3Perf |
| Stalls when ships are destroyed: x3rw's README lists "no freezes when ships are destroyed or while loading" among its fixes, which suggests the original stalls there. For TC: find the longest single frames in X3Perf's battle logs and see whether they line up with destructions (the destroy hooks already count them per second); if they do, measure what runs in those frames (P-1 frame map) before any change | Idea (2026-12-24); measurement first |
| Lessons for engine rewrites: a short doc (docs/LESSONS_FOR_REWRITES.md) of what X3Perf proved wasteful in TC's own logic, how it was proved and what removing it saved (animation walk revisits, repeated keyframe searches, collision pairs, the per-millisecond event loop, where battle time goes once P-1 is done); D3D9/D3DX findings marked as not relevant to new renderers. Published openly so rewrites (x3rw, X3 Engine Reconstruction) can use it, and sent to their authors. Optional companion: an outside-in benchmark of x3rw on the desktop (same save and battle script, PresentMon, its script profiler), reported as data, no changes to its files | Idea (2026-12-24, owner); low priority, no date: not before R-6 and P-1 are done, and only when the owner wants it |
| Project link in the program: the repository address in the X3Perf.log header and in the DLL's file properties, so any copy points back | Idea (2026-12-22); its own build |
| GOG version: compare its X3TC.exe with Steam's; if it differs, recognise the executable and keep one set of addresses per version | Idea (2026-12-22); needs a GOG copy to test on |
| Choose a licence and publish the repository | Done 2026-12-22: MIT licence (Copyright (c) 2026 Steven DeZalia), repository public at https://github.com/StevenDeZalia/X3Perf; scripts carry the licence notice |
| Style pass (comments, formatting, names, constants, file split, casts) | Done at 1.19.5 |

## Leads not yet investigated

- Node-registry and render-node caches noted in RELATED.md (unverified for TC).
