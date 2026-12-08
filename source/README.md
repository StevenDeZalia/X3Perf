# X3Perf 1.5: faster rotation math in the game (with a safety COMPARE)

1.4 measured the game's rotation math (quaternion slerp, 0x4F2240) at ~85-90 ns per call,
~12,300 calls per frame on X01, and fast versions at ~10 ns with 1-unit differences on
about 1 value in 1,000-3,000. 1.5 lets the game actually use a faster path.
History: top of `X3Perf.cpp` and `..\CHANGES.md`. Design: `..\1.4\DESIGN.md`.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.5` then `build.bat`.

## Hotkeys (Fn Lock on)
| Keys | Does | You hear |
|---|---|---|
| Ctrl+Shift+F11 | cycle math path x87 -> Exact -> SSE2 -> AVX -> Auto | "Math: S S E 2" / "Math: Auto, A V X" ... |
| Ctrl+Shift+F8 | math compare on/off | "Math compare on/off" |
| Ctrl+Shift+F10 | walk ORIGINAL <-> REPLACEMENT | "Walk: Replacement" ... |
| Ctrl+Shift+F9 | walk cycle | |
On load you hear e.g. "X 3 Perf ready. Walk: Original. Math: Auto, A V X. Compare on."
The window title shows both, e.g. `[X3Perf: Walk ORIGINAL | Math AUTO-AVX (compare)]`.

## Test plan
1. **Compare run** (ini default MathCompare=1): X01, 5 minutes normal + 5 minutes SETA.
   The game uses its own results; the log shows how often Auto's result differs
   (`math_cmp_diff_values`) and by how much (`math_cmp_max_diff`, should be 1).
2. **Exact check**: Ctrl+Shift+F11 to "Exact" with compare on: differences should be 0.
3. **Speed A/B**: Ctrl+Shift+F8 (compare off), then alternate x87 and Auto with
   Ctrl+Shift+F11 every ~60 s, a few times. Compare `walk_ms_avg` and frames per second.
4. **Behaviour**: a longer session on Auto with compare off, then save to slot 9,
   reload in the plain game.

## New log columns (X3Perf.log)
`math_path` (path actually running), `math_compare` (0/1), `rotation_calls_per_frame`,
`math_cmp_calls`, `math_cmp_diff_values`, `math_cmp_max_diff`, `math_cmp_diffs_over_1`.
