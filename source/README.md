# X3Perf 1.19.18: repeated SetVector / SetMatrix measurement

Built from 1.19.16 (the base; 1.19.17's EvaluateAssignment measurement is not carried over). One
change, measurement only: SetVector and SetMatrix are wrapped (D3DXSetMeasure=1; off by default,
on in this build's ini). ROADMAP.md R-1 step 3.

Why: in battle about 70% of SetMatrix and 66% of SetVector calls set a parameter to the value it
already has (1.19.9 / 1.19.12). Unlike SetFloat / SetInt / SetBool, D3DX does not ignore those:
SetMatrix always restamps the parameter (decompiled code), so every preshader that reads it looks
changed and runs. With the preshader skip on, the remaining preshader time is ~0.22 ms per battle
frame; this build measures how much of it only comes from repeated sets.

What it does: the wrappers copy the parameter's stored value, call D3DX unchanged and compare. For
each preshader run with changed inputs, it checks whether every changed input was only set again
to the same value since the pass last ran (writes by other setters count as real changes). Those
runs, and their time, are what dropping repeated sets could save on the preshader side.

Logs:
- X3Perf-preskip.log, five new columns per second: sets, sets_same, sets_untracked (handles that
  are not direct pointers), step3_runs, step3_ms_per_frame.
- X3Perf.log every 60 s: "D3DX set measurement at ...": session totals.
The game's results are not changed. The preshader skip stays on by default.

Decision (written before the test, ROADMAP.md R-1 step 3):
- Go on to a shadow check if step-3 runs save at least 0.05 ms per battle frame (step3_ms).
- Drop step 3 if under 0.02 ms per battle frame.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.16 1.19.18   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 18 ready", run x3perf.3mindelay.battle
   and leave the view alone until the battle is over. Exit the game.
   Pass: X3Perf.log shows "D3DX set measurement (v1.19.18): on" and the 60-second "D3DX set
   measurement at" lines; skip differences 0; 0 unsafe and 0 safety failures; no crash.
