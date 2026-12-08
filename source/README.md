# X3Perf 1.3: REPLACEMENT unlocked (A/B timing and behaviour test)

Same walker and per-node handling as 1.2 (which passed COMPARE: 146,084 frames,
0 mismatches). Design: `..\1.2\DESIGN.md`. History: top of `X3Perf.cpp`, `..\CHANGES.md`.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.3` then `build.bat`.

## Hotkeys (in game)
- **Ctrl+Shift+F10**: toggle ORIGINAL <-> REPLACEMENT (use this for A/B).
- **Ctrl+Shift+F9**: cycle ORIGINAL -> COMPARE -> REPLACEMENT.
Every switch is written to `X3Perf.log` with its time.

## Test plan
1. **A/B timing** on X01, SETA off, camera still: inject (starts ORIGINAL), wait 60 s,
   press Ctrl+Shift+F10 (REPLACEMENT), wait 60 s, press again, repeat 3 times.
   Then the same with SETA on. Compare `walk_ms_avg` and frames per second between modes.
2. **Behaviour**: 30 minutes in REPLACEMENT with SETA. Watch ships, stations,
   docking and animations. Save into an UNUSED slot (benchmark slots are read-only),
   quit, restart the game WITHOUT X3Perf, load that save, check it plays normally.
3. If anything looks wrong at any point: press Ctrl+Shift+F10 to go back to
   ORIGINAL, note the time, and send the logs.

Log columns are the same as 1.2 (see `..\1.2\README.md`).
