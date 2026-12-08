# X3Perf 1.2: exact-equivalent universe walk (ORIGINAL / COMPARE / REPLACEMENT)

Design and reasoning: `DESIGN.md`. Version history: top of `X3Perf.cpp` and `..\CHANGES.md`.
Target: `X3TC.exe` 3.4 Steam, SHA-256 `17584e39...26b4`. On any other build nothing is patched.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.2` then `build.bat`.

## Validation order (do not skip steps)
1. **COMPARE** (the default in `X3Perf.ini`): start the game, load a save, run
   `X3PerfInject.exe`, play or idle 10 minutes. Repeat on X01, X10, a busy sector, and with SETA on.
   Pass = `compare_mismatched_roots` is 0 on every line of `X3Perf.log` and
   `X3Perf-compare.log` has no detail lines. Any mismatch: stop and send the logs.
2. Only then set `AllowReplacement=1`.
3. **A/B timing**: in one session press **Ctrl+Shift+F9** to cycle
   ORIGINAL -> COMPARE -> REPLACEMENT; each switch is logged. Compare `walk_ms_avg`.
4. **Behaviour check**: 30 minutes in REPLACEMENT with SETA, save to a NEW slot,
   reload in the normal game (no X3Perf), check ships, stations and animations look normal.

## Log columns (`X3Perf.log`, one row per second)
| Column | Meaning |
|---|---|
| mode | mode used during that second |
| frames | frames in that second |
| walk_ms_avg / max | time in the whole walk per frame |
| visits_avg | nodes visited per frame |
| active_avg | nodes whose per-node work ran (COMPARE and REPLACEMENT only) |
| compare_frames | frames checked in COMPARE |
| compare_mismatched_roots | top-level subtrees where the new walker disagreed with the original |
| compare_skipped_roots | subtrees too deep to compare (should be 0) |
| depth_fallbacks | REPLACEMENT subtrees handed back to the original code (should be 0) |

Note: COMPARE walks every subtree twice (dry run + original), so its timing is slower than either mode.
