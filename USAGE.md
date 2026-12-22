# Usage

Applies to 1.18.3. Each version folder has its own `X3Perf.ini` and `HOTKEYS.txt`, which are the
authority for that build.

## Running

1. Start X3: Terran Conflict from Steam and load a save.
2. Run `X3PerfInject.exe` from the version folder.
3. Confirmation: a voice says "X 3 Perf 1 point 18 point 3 ready" followed by the active settings, and
   `X3Perf.log` appears in the folder with a `# hooks installed` line.

Settings are read once at injection. Shortcut changes are not saved: re-injecting starts again from
`X3Perf.ini`.

## Settings (`X3Perf.ini`, section `[X3Perf]`)

| Setting | Default | Values | Effect | Use |
|---|---|---|---|---|
| `Mode` | CACHED | ORIGINAL, COMPARE, REPLACEMENT, CACHED | Scene walk mode | Normal: CACHED |
| `AllowReplacement` / `AllowCache` | 1 / 1 | 0, 1 | Permit the replacement / cached walk | Normal |
| `SafetyEvery` | 120 | N | Every Nth cached frame is a checked full walk; a failure turns the cache off | Normal |
| `MathPath` | Auto | Auto, x87, Exact, SSE2, AVX | Rotation maths path | Normal: Auto |
| `MathCompare` | 0 | 0, 1 | Count differences from the game's maths (game's result kept) | Test |
| `Census` | 1 | 0, 1 | Change hooks and cache-compare checks (active in REPLACEMENT) | Test |
| `ProjectEvery`, `StackCheckEvery`, `WriterTrace`, `MaxCacheDetails`, `MaxMismatchDetails` | 10, 50, 1, 200, 50 | N | Development checks from 1.6-1.7 | Test |
| `KeyFast` / `KeyHint` / `KeyPrefetch` | 1 / 1 / 1 | 0, 1 | Keyframe hints and prefetch | Normal |
| `KeyCompare` | 0 | 0, 1 | Run the game's key search too and count differences | Test |
| `PrefetchDistance` | 6 | N | Nodes ahead for prefetch (3-16 tested: no difference) | Normal |
| `SkipMode` | 2 | 0 off, 1 loose list, 2 loose + scene lists | Idle-root skip | Normal |
| `PartialCreate` | 2 | 0 off, 1 shadow, 2 on | New inactive nodes don't force a full walk | Normal |
| `PendMode` | 1 | 1 new, 2 check, 0 old | Pending-node check method | Normal: 1 |
| `MsLoopFast` | 1 | 0, 1 | Millisecond event loop shortcut | Normal |
| `CollideMeasure` | 1 | 0, 1 | Time the collision pass and sample its list sizes | Normal |
| `ColMode` | 2 | 2 on, 1 shadow, 0 off | Collision pair skipping | Normal: 2 |
| `ColShadowEvery` | 8 | N | Shadow pass interval in ColMode 1 (mode 2 uses every 64th) | Test |
| `ColSkipMinObjects` | 0 | N | Skip only when a pass has at least N objects | Normal: 0 |
| `ColABSeconds` | 0 | N | Switch collision skipping on/off every N seconds | Unattended A/B tests |
| `ShotCount` | 1 | 0, 1 | Shot counter (list 0) | Measurement |
| `XInputMode` | 2 | 2 on, 1 shadow, 0 off | Controller check | Normal: 2 |
| `XInputRetryMs` | 1000 | ms | How long "not connected" is remembered | Normal |
| `FrameTiming` | 1 | 0, 1 | Present timing, CPU time, P-/E-core counts | Measurement |
| `D3DXCount` | 0 | 0, 1 | Count calls to the game's d3dx9_37 imports | Measurement |
| `Profile` / `ProfileEvery` / `ProfileTop` | 0 / 30 / 5000 | | Sampling profiler | Measurement |
| `Voice` | 1 | 0, 1 | Spoken announcements (beeps if speech is unavailable) | Normal |
| `LogFile`, `CacheFile`, `CompareFile`, `CollideFile`, `InputFile`, `ShotFile`, `ProfileFile` | see below | file names | Log names, written next to the DLL | |

## Controls and keyboard shortcuts

All are Ctrl+Shift + a key, pressed while the game is in front. Each press is announced and logged.

| Shortcut | Controls | Starts at | Presses from start |
|---|---|---|---|
| Ctrl+Shift+Insert | Controller check | On | Off 1, Shadow 2, On 3 (on the Latitude 7430 hold Fn too) |
| Ctrl+Shift+F12 | Collision pair skipping | On | Shadow 1, Off 2, On 3 |
| Ctrl+Shift+F4 | Partial create | On | Off 1, Shadow 2, On 3 |
| Ctrl+Shift+F1 | Pending check | New | Check 1, Old 2, New 3 |
| Ctrl+Shift+F2 | Idle-root skip | All | Loose 1, Off 2, All 3 |
| Ctrl+Shift+F6 | Key search | Fast | Original 1, Fast 2 |
| Ctrl+Shift+F5 | Key compare | Off | On 1, Off 2 |
| Ctrl+Shift+F3 | Millisecond loop | Fast | Original 1, Fast 2 |
| Ctrl+Shift+F9 | Walk mode | Cached | Original 1, Compare 2, Replacement 3, Cached 4 |
| Ctrl+Shift+F7 | Walk: Cached <-> Replacement | Cached | Replacement 1, Cached 2 |
| Ctrl+Shift+F10 | Walk: Replacement <-> Original | Cached | Replacement 1, Original 2 |
| Ctrl+Shift+F11 | Maths path | Auto | x87 1, Exact 2, SSE2 3, AVX 4, Auto 5 (unavailable paths skipped) |
| Ctrl+Shift+F8 | Maths compare | Off | On 1, Off 2 |

## Logs and output files

All are written next to `X3Perf.dll` and appended to (one header line per session).

| File | Written when | Contents |
|---|---|---|
| `X3Perf.log` | Every second | Main CSV: frame times, walk, cache, collision, controller, safety counters; `#` lines for settings, modules and every switch |
| `X3Perf-cache.log` | On events | Cache details: rebuild reasons, first mismatches |
| `X3Perf-collide.log` | Every 10 s | Object count of each of the 32 collision lists (maximum per 10 s); D3DX call rates if enabled |
| `X3Perf-input.log` | Every second | Controller calls, calls passed to XInput, cache answers, time spent, check counters |
| `X3Perf-shots.log` | Every second while list 0 is in use, plus one line per battle | Shots in flight, fired and ended per second, lifetime, types; battle summaries |
| `X3Perf-compare.log` | On differences | Maths / walk compare details |
| `X3Perf-exports.log` | At start | Export tables of system DLLs (names for profile addresses) |
| `X3Perf-profile.log` | Every `ProfileEvery` s (only with `Profile=1`) | Sample counts per address and return address |

## Test modes

Shadow, Compare and Check modes run the game's code and the fast path side by side, so they cost
speed. They exist to prove the fast paths (see TESTING.md). For normal play leave every setting at
its start value.
