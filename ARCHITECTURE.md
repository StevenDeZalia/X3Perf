# Architecture

X3Perf is one DLL (`X3Perf.dll`) loaded into the running 32-bit game by a small injector
(`X3PerfInject.exe`). It redirects a few of the game's calls and jumps to its own code, which either
measures, checks, or does the same work faster. Every feature can be switched back to the game's own
code at runtime.

All addresses are for X3TC.exe 3.4 (Steam), loaded at 0x00400000.

## Overview

```
X3PerfInject.exe --CreateRemoteThread(LoadLibraryW)--> X3TC.exe
                                                        |
                                                X3Perf.dll install thread
                                                  1. read X3Perf.ini, open logs
                                                  2. check exe base and every patch site's bytes
                                                  3. suspend the game's other threads
                                                  4. write redirects (call targets, jumps, import slots)
                                                  5. resume
                                                        |
               game thread, every frame: walk -> transform -> collision -> ... -> Present
                                           |                    |                  |
                                     cached walk,         pair skipping,     frame timing,
                                     key hints,           shot counter       hotkeys, logs
                                     fast rotation maths
```

## Source layout

`X3Perf.cpp` holds the header (how to read the code, file map) and includes the component files in
`src\` in a fixed order: `state`, `walk`, `key_hints`, `walk_extras`, `cached_walk`, `math_speech`,
`change_hooks`, `writer_trace`, `profiler`, `census`, `frame_timing`, `collision`, `shots`,
`collide_hook`, `d3dx_exports`, `frame_window`, `ui`, `controller`, `driver`, `patching`,
`install` (`.inc`). They form one compilation unit, on purpose (decision 0008: splitting would need link-time code generation, which made battles slower); each relies on the ones before it. The rotation
maths kernels are separate files (`Slerp*.cpp`) compiled with their own instruction sets.

## Components

### Injector (`X3PerfInject.cpp`)

- **Purpose:** load `X3Perf.dll` from its own folder into the one running `X3TC.exe`.
- **How:** process snapshot by name; `VirtualAllocEx` + `WriteProcessMemory` for the DLL path and a
  tiny loader stub; `CreateRemoteThread` runs the stub, which calls `LoadLibraryW` and records the
  error code, so a failed load is reported in plain words.
- **Must be built as x86** (compile-time check).

### Install and safety framework (`X3Perf.cpp`)

- **Purpose:** apply each feature only if the game matches what it was written for.
- **Checks:** exe loaded at 0x00400000; `BytesMatch` on the exact bytes at every patch site; import
  slots must point into the expected DLL (and match `GetProcAddress`); CPU features via CPUID and
  XGETBV.
- **On failure:** that feature stays off and the log says why; the others still install.
- **Writes:** with the game's other threads suspended; `VirtualProtect` around each write;
  `FlushInstructionCache` after code changes.

### Scene / animation walk

- **Game code:** walk driver 0x48FDF0 (loose-node list at manager +0x28, then each scene's lists at
  +8 and +0x1C); per-node visit 0x48FB50 (self-work 0x48FB84); pose 0x48E4C0; key search 0x497390;
  manager pointer `[0x60464C]`.
- **Modes:** ORIGINAL (game's walk) / COMPARE / REPLACEMENT (exact re-implementation) / CACHED.
- **CACHED:** a list of the ~12,000 nodes (of ~54,000) that animate, kept per root. 18 change hooks
  (node create / attach / detach / destroy, animation start / event, and the per-object root sort
  0x47D250) mark the cache dirty only when a change can matter. Roots must appear in the expected
  order; anything unexpected resumes a full walk from that point.
- **Idle-root skip:** in cached frames only roots with cached work are visited (loose list from
  0x48FE05; scene lists from 0x48FE1A).
- **Partial create / pending check:** new nodes that are not active do not force a full walk;
  nodes whose animation started off-tree are tracked in a small pending set.
- **Keyframe hints:** the 3 calls from pose code to 0x497390 (0x48E5D4, 0x48E798, 0x48E9A0) try last
  frame's key index first, accepted only if it passes the game's own bracket test; key data is
  prefetched 6 nodes ahead.
- **Millisecond loop:** the 13-byte increment at 0x48FD45 steps to the next `i % 33 == 1`.
- **Safety:** every 120th cached frame (`SafetyEvery`) is a full walk checked against the cache; any
  mismatch turns the cache off for the session.

### Rotation maths

- **Game code:** quaternion interpolation (slerp) 0x4F2240, x87.
- **Paths:** x87 (game), Exact (C port, bit-identical), SSE2, AVX+FMA; Auto picks the best the CPU
  and Windows support. SIMD code lives in separate files compiled with their own `/arch`.
- **Accuracy:** 0.051% of output values differ from the game's, each by exactly 1/65536 (the game's
  fixed-point step); Exact path has 0 differences. `MathCompare` keeps the game's result and counts
  differences.

### Collision / proximity pass

- **Game code:** pass 0x45DC90 (`__stdcall`, one argument), one call per frame from 0x43AF6F; 32
  object lists at `[obj+0x50]`, 0xC apart, each `{Head, 0, TailPred}` (end marker = header+4);
  object +0x40/+0x44 flags, +0x48 type, +0x4A subtype, +0x70 -> position (+0x30/+0x34/+0x38),
  +0xA4 radius. Pair loop: pair start 0x45DE54, next pair 0x45E9D0, loop end 0x45E9E1; generic
  accept 0x45D250.
- **Reject rules (MEDIUM: from code reading, confirmed by shadow checks):** type 0 in the pair: any
  axis farther apart than the radius sum; type 7: any axis > round(rsum*3)+250,000; types 4 and
  0x14/0x5C: never predicted; otherwise integer distance (with margin) > rsum*1.01; flag rejects on
  the inner object.
- **Trusted-order skipping:** at each pass a compact copy (20-byte record per object) is taken. At
  each pair start X3Perf scans the copy from the game's current object and hands the first pair the
  game must see to the game's own code. Before trusting the copy, the handed object's live `prev`
  must equal the copy's previous object; at a list's end, the header's tail must be unchanged.
  Otherwise it falls back to following live pointers (1.15.1 method).
- **Why trusting the order is safe:** 1.16-1.16.2 checked ~3.1 billion pairs: no object was removed
  or reordered during a pass; additions happen only at a list's tail (29 AddTail sites, e.g. inline
  at 0x443802 / 0x44A4C2).
- **Safety:** every 64th pass is a shadow pass (game's loop, with model / copy / refresh / order
  checks).
- **Shot counter (1.18.3):** list 0 (empty in calm, fills in fights) compared between passes.

### Controller check

- **Game code:** `XInputGetState` (XINPUT1_3 ordinal 2) through the thunk 0x4FB456 = `jmp [0x532304]`,
  called from 0x4CE458, 0x4D420B and 0x4D5DE4 (in practice once per frame from 0x4D5DE4).
- **Change:** the import slot 0x532304 points at a wrapper. On: a slot that reported "not connected"
  answers that itself for `XInputRetryMs` (1,000 ms); a connected controller always goes to XInput.

### Measurement

- **Frame timing:** Present wrapper 0x4DA500 (one caller 0x4E3817); frame interval; game-thread and
  process CPU; P-/E-core of the game thread.
- **Transform pass timing:** 0x4729B9-0x4729EC.
- **Sampling profiler:** a thread suspends the game thread ~500 times a second and records the
  instruction address and two return addresses; export tables of system DLLs are dumped to name them.
- **Census, cache compare, writer trace:** development tools from 1.6-1.7.3 (hardware data
  breakpoints via a vectored handler found the root sort 0x47D250).

### User interface

- **Hotkeys:** polled once per frame with `GetAsyncKeyState` (Ctrl+Shift + key).
- **Speech:** Windows SAPI on its own thread announces settings; beeps if speech is unavailable.

## Data flow (one frame)

1. Walk driver: cached or full walk; per node: pose (key search, rotation maths).
2. Transform pass (timed).
3. Collision pass: copy taken; trusted-order skipping during the game's pair loop; shot counter.
4. Input polling (controller check).
5. Present (timed); hotkeys polled; once a second, log lines written.

## External interfaces

| Interface | Assumption | Verified by | If it fails |
|---|---|---|---|
| X3TC.exe 3.4 code | Exact bytes at each patch site | `BytesMatch` per site at install | Feature not installed; logged |
| Exe base | 0x00400000 | `GetModuleHandle(NULL)` | Nothing installed |
| XINPUT1_3 import | Slot 0x532304 = `XInputGetState` | Owner module + `GetProcAddress(ordinal 2)` | Controller check off |
| d3dx9_37 imports | Slots point into d3dx9_37 | Address range | Counters off |
| CPU | SSE2 / AVX / AVX2 / FMA as reported | CPUID + XGETBV (OS support) | Slower path used |
| Game data layouts | List headers, object fields as above | Shadow passes, safety walks at runtime | Feature returns to game code |

## Modes and switches

| Feature | Modes | Test-only modes |
|---|---|---|
| Walk | ORIGINAL / REPLACEMENT / CACHED | COMPARE |
| Rotation maths | x87 / Exact / SSE2 / AVX / Auto | MathCompare |
| Keys | Fast / Original | KeyCompare |
| Collision | On / Off | Shadow |
| Partial create | On / Off | Shadow |
| Pending check | New / Old | Check |
| Controller | On / Off | Shadow |

## Threading and timing

- All patched code runs on the game thread (the engine is single-threaded for simulation, traversal
  and Direct3D).
- Extra threads: install (exits after install), speech, beep (fallback cue), profiler sampler (only
  with `Profile=1`), writer-trace helper (development only).
- Counters shared with other threads use interlocked operations; everything else is game-thread only.

## Failure handling

- Reads of game memory that could fail are wrapped in SEH (`__try`), so a bad pointer turns a
  feature off instead of crashing the game.
- Runtime checks (safety walks, shadow passes) switch a feature back to the game's code on any
  disagreement, for the rest of the session.
- Text buffers are cut to fit (lesson from the 1.18.1 crash, see docs/experiments/).

## Glossary

| Term | Meaning |
|---|---|
| Node | An entry in the engine's scene / animation tree |
| Root | A top-level node of a list the walk driver iterates |
| Active node | A node that does animation work this frame |
| Cached frame | A frame walked from the cached list instead of the full tree |
| Pass | One run of the collision function (once per frame) |
| Pair | Two objects the collision pass compares |
| Shadow | Run the game's code and check what the fast path would have done |
| Sealed | A tested version frozen with its logs and checksums |
| SETA | The game's time-acceleration mode |
