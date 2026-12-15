# X3Perf 1.19.8: shot counter off by default

Built from 1.19.5 (the tested base; 1.19.6 and 1.19.7 were rejected, decision 0008). One change:
the shot counter added in 1.18.3 is off by default.
- `X3Perf.ini`: `ShotCount=0` (was 1).
- Built-in default when the setting is missing: 0 (was 1), in `src\install.inc`.
- No `X3Perf-shots.log` is written unless `ShotCount=1`.

Why: it answered its question in 1.18.3 (shots in flight per battle) and costs up to 0.08 ms per
battle frame. The 1.19.5 overnight run (16.7 h, 2026-12-14/15) already ran with ShotCount=0: no
issues, all safety counters 0.

Runtime text says 1.19.8 (same length as before).

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.5 1.19.8
   Expected: the instructions differ by one value (the built-in default, 1 -> 0); everything else
   the same, plus the version text in .rdata.
3. Short test: load the test save, inject, hear "1 point 19 point 8 ready", run x3perf.battle and
   let it finish. Pass: no X3Perf-shots.log in the folder, 0 unsafe and 0 safety failures.
