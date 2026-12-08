# X3Perf 1.4: rotation-math lab (measurement only)

Measures whether faster rotation math (SSE2, SSE4.1, AVX+FMA) is worth it, using the
game's own inputs, without changing anything the game computes. Design: `DESIGN.md`.
History: top of `X3Perf.cpp` and `..\CHANGES.md`. Walk modes and hotkeys are as in 1.3.1.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.4` then `build.bat`.
The build compiles five source files, each with its own instruction-set setting.

## Run
1. Start the game, load **X01**, SETA off, then run `C:\X3Logs\X3Perf\1.4\X3PerfInject.exe`.
   You hear one low beep (walk in ORIGINAL; the math lab runs in every mode).
2. Leave it **3-5 minutes**: about 20-30 benchmark rounds. Then the same with SETA on if you like.
3. Optional: repeat on the desktop (13900KS) to compare CPUs.

## X3Perf-math.log
Header: CPU features found, which implementations are available or skipped (and why),
and the x87 precision the game thread runs with. Then one line per implementation per round:

| Column | Meaning |
|---|---|
| calls_per_frame | rotation calls per frame (average since the previous round) |
| samples | recorded calls each implementation was timed on |
| impl | `orig_x87` (the game's function), `port_x87` (C port), `sse2`, `sse41`, `avx_fma` |
| ns_per_call | time per call |
| exact_pct | % of output values identical to the game's |
| max_diff_units | largest difference, in 1/65536 units |
| diffs_over_1 | output values more than 1 unit off |
| projected_ms_saved_per_frame | calls_per_frame x (orig ns - this ns) |

Expected: `orig_x87` 100% exact (re-running the game's own function). `port_x87`
close to 100% (checks our reading of the code). The game's own frames are not slowed,
except one sample frame every 10 s and a benchmark of well under 1 ms on the next frame.
