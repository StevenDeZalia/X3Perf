# Related work (read 2026-12-09)

Projects by others that touch the same engine. Read for ideas and for documented failures;
no code copied (x3-mod states no licence; x3kc is MIT).

**Rule: nothing here counts as fact for X3Perf until we confirm it on TC 3.4** (our disassembly,
Ghidra or a measured run). Their notes are leads and cross-checks where our work overlaps.
Marks below: **[confirmed]** = checked by us, with how; everything else is **unverified**.

## x3-modern (github.com/asvetliakov/x3-mod)

Copy: `C:\X3Logs\Apps-Tools\x3-mod-main.zip` (SHA-256 c25faf84...3ed5, docs up to 2026-11-05).
X3: Albion Prelude / Farnham's Legacy, non-Steam exe (X3AP.exe SHA-256 fdbf3418...f8ab), loaded
as a `d3d9.dll` proxy with byte-checked in-memory patches (same method as ours; no injector).
About 19 MB of design notes, reverse-engineering notes and measured run ledgers.

### Same code as ours (AP address -> TC 3.4 address) [confirmed 2026-12-09: TC disassembly of 0x48FB84-0x48FDB2 has the same steps in the same order; AP addresses themselves not checked]

| AP (their notes) | TC 3.4 (ours) | What |
|---|---|---|
| `0x0048f550` "cutevent", scene-graph animation tick | `0x0048FDF0` walk driver | walks `R+0x28` loose nodes, then every scene's `+8` and `+0x1C` lists, then cut instances (hash `R+0x84`) |
| `0x0048f2b0` post-order node visit | `0x0048FB50` (self-work `0x0048FB84`) | identical structure: cut lookup in hash `R+0x80`, track = `[cut+0x50] + idx*0x58`, `[node+0x1E4]` = last time |
| per-millisecond event loop `0x0048f3c0` (`/33` magic 0x3e0f83e1) | `0x0048FC60`-`0x0048FD4C` | per animated node with track events: one iteration per game ms of the frame, to find `i % 33 == 1` and call script `CutEvent("frame", ...)` |
| `0x0048dc20` keyframe interpolation | `0x0048E4C0` ScenePose | |
| `0x00496d30` binary key search | `0x00497390` | |
| `R = *0x00608518` | `R = *0x0060464C` | body/render manager; `R+0xC` hash = every live node (count at `[[R+0xC]+0xC]`) |

Their reading agrees with our earlier Ghidra work (node 0x270 / 0x790 bytes, flags 0x1 / 0x200 / 0x1000 /
0x4000, `+0x258` cut, `+0x25C` track). New to us (unverified for TC): `[[R+0xC]+0xC]` is a free live-node count.

### Their findings that matter for X3Perf (all unverified for TC unless marked)

- **Scene-node leak (their run383).** The engine's dust-scene fill (AP `0x0041efc0`, INS
  `INS_UpdateDustScene`) allocates a node before checking the dust body; if the body is missing it
  drops the node on the loose list `R+0x28` every frame. Mayhem 3: 27 nodes per frame, animation
  tick 0.05 -> 12.3 ms over 6,600 frames (76.5 ns per node per frame). Stock AP has one affected
  background (45 `xtmgreenring`). Our tick walks the same loose list, so a TC sector whose background
  lacks dust bodies would show the same growth. Our walk grew slowly overnight (1.7.6: active nodes
  12,257 -> 13,744 in 8 h, tree ~54,000 -> ~59,000); worth a check with the live-node count.
- **Millisecond loop** (loop itself [confirmed] present in TC at 0x48FC60-0x48FD4C). Exact lever they listed but did not build: step straight to the next
  `i % 33 == 1` (same CutEvent calls in the same order). Cost scales with frame time, so it grows
  under SETA. Candidate for us once we count nodes with track events.
- **Collision (AP `0x0045d250`).** All-pairs loop with an FSQRT per pair owned 26 ms of a busy frame.
  Their integer bounding-box reject (culled ~17% of pairs) gave **no measurable gain**: a documented
  failure to avoid repeating.
- **Multi-threading the engine: closed by structure** (one thread for simulation, traversal and every
  D3D call; non-MULTITHREADED device; traversal mutates node state). Matches our view.
- **Render side:** per-draw cost dominates busy views; merged-LOD overlay and small-part culling are
  their levers (rendering-bound case near our complex, ~47 fps). O(n^2) linked-list bubble sort of the
  draw queue (AP `0x0047e620`) bounded under 1 ms. Render-node cache walk (AP `0x0047d9c0`) does
  `malloc(0x70)` on a miss with no free: possible memory growth (our Priority 12).
- **Media-cue lookup** (AP `0x00498140`): a missing negative cache cost 390 ms frames; fixed by
  caching. Shows the kind of exact per-frame fix that pays.
- Profiler caution (their sampling-profiler.md "Limits"): stale return addresses and sampling bias;
  treat sample shares as evidence to confirm. Same lesson as our 1.8 -> 1.9 result.

## x3kc (github.com/DIMOSUS/x3kc, MIT)

Decompiler/compiler for the KC script objects (`x3story.obj`) of TC and AP, MSCI tools, a script VM
emulator. Its docs refer to **x3_src**, a rewrite of the exe (AP / FL builds, with bug fixes and a
script profiler), not published. Lists exe bugs with addresses, e.g. `J3D_GetPathPosAndRot` uses the
rotation key count for the last position key and the reverse (AP 0x004953c8).
Same author: x3model (below), x3wcx.

## x3model (github.com/DIMOSUS/x3model, MIT)

Copy: `C:\X3Logs\Apps-Tools\x3model-main.zip` (SHA-256 cb280d29...bc8). Converts models and scenes to
FBX and back; `docs/scene_format.md` documents the scene ("cut") format and the engine's animation code
from AP addresses, and claims the same format for TC. `tools/x3scene.py` (Python, standard library) reads
every scene of an installed game and evaluates the animation.

Their scene layout, checked against our TC code:
- **Part (track) record, 0x58 bytes** = what we call the path record (`rec`):
  `+0x00/+0x04` position keys (count, array; 0x50-byte keys), `+0x08/+0x0C` rotation keys (0x50),
  `+0x10/+0x14` target keys (0x50), `+0x18/+0x1C` roll keys (0x0C), `+0x20/+0x24` colour keys (0x14),
  `+0x28/+0x2C` FOV keys (0x0C), `+0x44/+0x48` notes {i32 time, char*}.
  **[confirmed]** against TC: ScenePose reads channels at `rec[0..5]` with 0x50-byte keys (our three key
  search sites); FUN_0048D760 reads the last key of six tracks at `rec[0..11]` with strides
  0x50/0x50/0x50/0x0C/0x14/0x0C (Ghidra decompile); the millisecond loop reads `[rec+0x44]` count and
  `[rec+0x48]` 8-byte entries (disassembly 0x48FC32-0x48FD61).
- Key record (0x50): `+0` time, `+4` flags, `+8..+0x18` TCB, `+0x20` value, `+0x30`/`+0x40` tangents or
  axis/quaternion. Unverified, but consistent with the offsets ScenePose reads (`+0x20` value).
- **Key time = running sum of each key's `dt`**, in ms; last key's dt is -1. Times therefore never decrease
  as long as no dt is negative. Unverified for TC data; consistent with 1.9's 857.9 M compared lookups
  with 0 mismatches. Their check tool could confirm it on the TC files.
- Key search: last key if t >= t_last, first if t <= t_0, else bisection to t_i <= t < t_(i+1); separate
  search functions for the short (0x0C / 0x14) tracks. Matches our reading of 0x497390 **[confirmed]**.
- Interpolation: position linear, or Hermite with Kochanek-Bartels tangents when key flag 0x4000; rotation
  quaternion slerp, or TCB "squad" when either key has 0x8000; 16.16 fixed point. Unverified for TC.
- Limit 20,000 keys per track.

## x3ui (github.com/FabricSoul/x3ui, MIT)

Copy: `C:\X3Logs\Apps-Tools\x3ui-main.zip` (SHA-256 e594fb74...600e). Linux AP overlay (LD_PRELOAD into
the 32-bit ELF `X3AP_main`, base 0x08048000), inactive. `src/struct_offsets.h` (game objects, sectors,
gravidar, ship commands) and `docs/x3-render-pipeline.md` (marks: D decompiled, L live-verified).

- **Different build, different layout.** Its scene-node offsets do not match the Windows exes: local position
  `+0x2c`, orientation `+0x3c`, flags `+0x118` there, versus position `+0x30` and flags `+0x12c` in x3model's
  and x3-mod's Windows notes. Addresses and offsets are not usable for TC; only the logic is.
- Useful logic (unverified for TC): logic objects point to their scene node at `obj+0x6c`; world transforms of
  **every** in-sector node are recomputed every frame (local -> world copy, then a recursive parent -> child
  composition), with no visibility or frustum gate. That is a second per-frame pass over all nodes besides the
  animation walk. In TC it is probably the scene-node transform update the x3-mod notes place at AP
  `0x00472044` -> recursive `0x0047b680` ("linear in scene nodes"). A later candidate for the same treatment
  as the walk (skip unchanged subtrees), after measurement.
- Position units: 500,000 raw units per km (agrees with x3model's "500 = 1 m").

## X3_Customizer (github.com/bvbohnen/X3_Customizer)

Data-file transforms. Performance-relevant: spacefly swarm leak (cited "85% SETA slowdown after 10
game days"), `SA_CleanUpObjects` sector-change delay with large complexes, beams vs bullets.
Replacing shot effects: little to no benefit (documented failure).
