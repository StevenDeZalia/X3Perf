# Related work (read 2026-12-09; X3 Engine Reconstruction and X3 Engine Rewrite added 2026-12-23, corrected 2026-12-24; GOG executables 2026-12-24)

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

## X3 Engine Reconstruction (github.com/pakompom/X3-reconstruction, MIT for their own code)

Read 2026-12-23. Copy: the owner's download of `X3-reconstruction-main.zip` (413 files, mostly C++20).
A reverse-engineered engine that runs TC 3.4, AP 3.3 and FL 1.3 from the player's installation on
Windows, Linux, macOS and (experimental) Android; TC and AP support is marked experimental. States it
was developed almost entirely by AI agents under human direction. Its licence file says the MIT grant
does not cover Egosoft's rights.

- **Same executable as ours for TC.** Comments give Windows TC addresses ("TC 0x..."), about 95 of
  them. **[confirmed 2026-12-23]** five spot checks against our X3TC.exe 3.4 Steam: 0x41F1D0,
  0x435B90, 0x43AE50 and 0x4E9E80 are function starts, 0x4251A0 is the instruction their comment
  describes. So its TC notes can be checked directly against ours.
- **Agrees with us:** 0x403690 = our GameMain (their CL_GameMain). The settings bits
  (`src/system/settings_flags.hpp`) match what 1.19.28 decodes from the launcher dialog
  **[confirmed]** by our launcher tests for AQC, antialiasing, anisotropic filtering, glow, ship
  colours, dynamic lights and vertex size optimisation; their name for VideoD3DFlags2 bit 14 is
  "disable manual codec control" (the launcher's "Use Alternative Video Playback"; not yet tested by
  us).
- **To check:** 0x4D1C70, our PauseTiming (MEDIUM), is their game-clock update
  (S_UpdateGameClocks), which spins until a whole millisecond has passed since the last update.
  That spin only matters above ~1,000 fps; worth a note, not a build.
- Its frame order (timers and Story, scene jobs, sector update with collisions, input, effects,
  render) is a cross-check for our frame map (P-1).

## How the three games' code relates (TC, AP, FL)

Read 2026-12-24 from X3 Engine Reconstruction's address notes (90 functions with TC and AP
addresses, 55 also with FL), cross-checked with x3-mod's AP addresses for our hot path. AP and FL
executables are not installed here, so nothing below is checked in their code yet (S-4).

| TC 3.4 (ours) | AP 3.3 (shift) | FL 1.3 (shift) | What |
|---|---|---|---|
| 0x403690 | 0x402780 (-0xF10) | 0x476C60 (+0x735D0) | GameMain |
| 0x435B90 | 0x434C30 (-0xF60) | 0x43E490 (+0x8900) | type table load |
| 0x48B130 | 0x48A890 (-0x8A0) | 0x4A6770 (+0x1B640) | |
| 0x4D1C70 | 0x4D1DF0 (+0x180) | 0x5003A0 (+0x2E730) | game clock (their name) |
| 0x4DF700 | 0x4DFD80 (+0x680) | 0x517E20 (+0x38720) | |

- **AP is TC's code with modest changes.** 87 of 90 AP addresses are within ~6 KB of TC's, and the
  shift changes smoothly through the file (-0x1790 near 0x425000, -0x8A0 near 0x48B000, +0x720 near
  0x4D2000): same source, same order, recompiled after edits.
- **The same shift on X3Perf's hot path** (x3-mod's AP addresses, an independent source): walk driver
  TC 0x48FDF0 / AP 0x48F550 (-0x8A0); ScenePose TC 0x48E4C0 / AP 0x48DC20 (-0x8A0); key search TC
  0x497390 / AP 0x496D30 (-0x660; the reconstruction shows -0x6F0 at 0x49C300).
- **FL has the same functions in another layout.** Shifts from -0x67720 to +0xBEC00, order not kept:
  rebuilt (probably a newer compiler and different link order), not patched.
- **Checked in the executables (2026-12-24, owner's Steam installs):** TC 3.4 and AP are both built
  with the same Visual Studio 2005 linker (8.0); TC's .text is plain. AP's Steam exe
  (SHA-256 ac5fd48d...42c6) carries Steam's DRM wrapper (`.bind` section): its code is encrypted on
  disk and only readable in the running game, so it cannot be compared from the file. FL
  (SHA-256 24ac6fb9...bd22) is built with a 2015-or-later linker (14.0, Control Flow Guard,
  SSE code): none of X3Perf's 60 TC function starts matches FL's code instruction for instruction,
  while the reconstruction's FL addresses (6 checked) are FL function starts. So FL is a rebuild
  with another compiler: same functions, different machine code.
- **For X3Perf (S-4):** AP looks portable by searching for X3Perf's existing byte signatures near the
  shifted addresses, one address set per executable; because AP's code is only readable while it
  runs, the first step is a measurement build that searches the running AP for X3Perf's signatures
  and logs where it finds them (changing nothing). FL needs each function found again, with new
  signatures: in effect a separate port.
- **GOG executables (checked 2026-12-24; the owner's GOG X3: Terran War Pack, files in
  D:\X3Logs\GOG X3).** All three are DRM-free, link the same libraries as the Steam ones minus
  steam_api.dll, and carry the same build dates (TC and AP 2017-11-28, FL 2021-11-04):
  - **TC** (SHA-256 681cd6bd...c29558af, 2,440,192 bytes): the same 3.4 code without the Steam
    parts. Of X3Perf's 15 patch-site signatures, none matches at the Steam address; those without
    absolute addresses inside are found again about 0x1750-0x1A30 bytes earlier. Of the 45 code
    addresses in GAME_FUNCTIONS.md, 42 are found exactly once by their first 40-64 bytes with call
    targets and absolute addresses masked (scene code -0x1A30, collision -0x19D0, key search -0x1750,
    slerp -0x1570); not found: GameModeLoop, SaveGame (Steam calls nearby) and the XInput import
    thunk. Global data moved about 0x3200 earlier (SceneManager 0x60464C -> 0x601448, GameState
    0x603064 -> 0x5FFE64, by the instructions that read them). A GOG port is an address table plus
    signatures with the new data addresses, then its own tests.
  - **AP** (SHA-256 fdbf3418...dd34f8ab, 2,153,984 bytes):
    plain code (.text entropy 6.6, no `.bind`), so readable from the file. Its hash matches the
    non-Steam X3AP.exe that x3-modern targets (fdbf3418...f8ab, above): x3-mod's AP addresses are
    addresses in this very file. 39 of the 45 TC code
    addresses are found in it with the same masked bytes, at the shifts x3-mod gives for AP (walk
    driver, visit and pose -0x8A0; key search -0x660; collision -0xA40). This confirms x3-mod's AP
    addresses for X3Perf's hot path from the code itself, and makes the GOG AP the place to start
    S-4 (no need to read the Steam AP while it runs).
  - **FL** (SHA-256 e7f3aad8...401dfbb8, 2,804,736 bytes):
    the Steam FL build without Steam: of 400 FL addresses from the reconstruction, 362 are found
    once, 328 of them at the same address. Still no TC code matches (another compiler), as for the
    Steam FL.

## X3 Engine Rewrite / x3rw (DIMOSUS; TC, AP and FL) and x3-ai-modkit (github.com/DIMOSUS/x3-ai-modkit, MIT)

Sources: a Reddit post shown by the owner (2026-12-23); the owner's download of
`x3-ai-modkit-main.zip`; the PC Games Hardware article "X3 Engine Rewrite: DirectX 12 and ray
tracing for the German space classic" (Philipp Reuther, 2026-12-15, saved by the owner as
`C:\X3Logs\X3 Engine Rewrite.pdf`). ModDB and the Egosoft forum were not readable from here.

- **By dimosus**, the author of x3kc (which X3Perf uses for the test scripts); probably the
  "x3_src" rewrite x3kc's docs mention. Released 2026-12-12, update 1.0.1 on 2026-12-14.
- **Runs TC 3.4 as well as AP 3.3 and FL 1.3** (with the FL community patch): its own 64-bit exes
  `X3TC_x3.exe`, `X3AP_x3.exe`, `X3FL_x3.exe` (plus `*_scriptdebug.exe`) and mod folders `tc_mod`,
  `addon1`, `addon2`, copied into the game folder beside the untouched stock exe. (An earlier note
  here said AP and FL only: the modkit's docs cover modding AP and FL only; the article shows the
  release includes TC.)
- **The release (owner's download `C:\X3Logs\x3rw_2026-12-19_8d1627c98`, build 2026-12-19, commit
  8d1627c98, read 2026-12-24):** compiled programs only (`X3TC_x3.exe`, `X3AP_x3.exe`, `X3FL_x3.exe`
  and `*_scriptdebug.exe` variants), per-edition mod folders (`tc_mod`, `addon_mod`, `addon2_mod`:
  a data catalogue, compiled shaders, fonts, `x3rw.default.ini`, README), DirectX 12 runtime and
  upscaler DLLs. Licences only for third-party libraries; no engine source and no public source
  repository found (DIMOSUS's public repositories: x3kc, x3model, x3wcx, x3-ai-modkit). Its README
  requires **Windows 11**, 64-bit. TC uses its own save profile (`Documents\Egosoft\X3TC_x3\save`;
  copy a save there to try it); logs in `tc_mod\x3rw.log`. Among its listed improvements: "No
  freezes when ships are destroyed or while loading; the frame is computed on several threads"
  (a hint that the original stalls on destruction; see the roadmap idea). X3Perf does not
  disassemble x3rw's programs: it is a fellow modder's closed work, and X3Perf works from TC itself.
- **Requirements:** 64-bit Windows; a DirectX 12 Ultimate GPU (feature level 12_2, Shader Model
  6.6: Radeon RX 6000 or GeForce RTX 2000 onward); an x86-64-v2 CPU (SSE4.2, POPCNT). Of the
  owner's machines only the desktop (RTX 3090 Ti) qualifies; the laptop's Iris Xe and a GTX 980 Ti
  do not.
- **What it changes:** deferred PBR renderer, TAA by default (FSR 4/3.1, DLSS 4/DLAA optional),
  ray-traced sun shadows, optional ray-traced GI, hybrid reflections and volumetrics; mesh shaders
  (thousands of objects in a few draw calls); multithreading (`jobs` in x3rw.ini, default -1 = auto,
  or `-jobs N`); bug fixes, HUD scaling, controller support, a chase camera. Game content and logic
  are meant to be unchanged.
- **Measured by PCGH (TC, 3840x2160 native, Ryzen 9 7900X, RTX 5070 Ti):** original with 4x MSAA
  318.3 fps average / 230.0 fps 1% low; x3rw with TAA and its ray-traced features on 377.2 / 343.0
  (+19% average, +49% 1% low). One scene, not a battle; the Reddit post's "~8x CPU-side" is the
  author's own figure. Not comparable with X3Perf's matched A/B numbers.
- **For X3Perf:** a different approach for different machines. X3Perf patches the original exe
  (injected DLLs have no effect on x3rw) and runs on any hardware TC runs on, with the original look;
  x3rw replaces the engine and needs a 2018-or-later GPU. A same-save comparison on the desktop
  (X01 and the battle script; frame times from PresentMon, since X3Perf's logs only exist in the
  stock exe) would show where each stands.
- One lever worth noting for TC (unverified for TC): x3rw's KC director finds the Mission Director
  cues that name an object through an index and skips cue branches with nothing to check, run or
  clean up, in the vanilla order, so "big fights cost much less script time" (modkit
  `docs/differences_from_vanilla.md`). If the P-1 frame map shows script time growing in battles,
  the same idea (same cue order, less searching) is a candidate here.

## X3_Customizer (github.com/bvbohnen/X3_Customizer)

Data-file transforms. Performance-relevant: spacefly swarm leak (cited "85% SETA slowdown after 10
game days"), `SA_CleanUpObjects` sector-change delay with large complexes, beams vs bullets.
Replacing shot effects: little to no benefit (documented failure).
