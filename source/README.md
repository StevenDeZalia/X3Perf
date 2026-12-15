# X3Perf 1.19.13: preshader shadow

Built from 1.19.12. One change, measurement only: the preshader shadow (D3DXPreShadow=1, needs
the D3DX profile; off by default, on in this build's ini).

Why: 1.19.12 showed that in battle 50-56% of preshader runs have no input changed since the
pass last ran (0.40-0.48 ms per battle frame in EvaluatePreShader). Skipping those runs is only
safe if a run with unchanged inputs writes exactly the output constants that are already there.
ROADMAP.md R-1 step 2b.

What it does: for each run with no changed input, it finds the preshader's output constants
(float, integer and bool registers in the effect's block memory, located from the decompiled
EvaluatePreShader), copies them before the run and compares them after it. Every 16th run with
changed inputs is checked the same way as a control, to show the comparison does see changes.
The game's results are not changed.

Logs:
- X3Perf.log every 60 s: "D3DX preshader shadow at ...": runs checked, identical, DIFFERENT;
  control runs checked and different; too big, faults, largest output. The first 16 differences
  are logged in full (assignment, block, register, value before and after).
- X3Perf-d3dx.log per second: PreShadow_calls / _same (checked / identical) and PreControl_calls
  / _same; their _ms is the shadow's own cost.

Decision (written before the test, ROADMAP.md R-1):
- Confirm: 0 differences over a battle, with the control showing differences (the comparison
  works). Then a later build can skip those runs.
- Reject: any difference. Then a run's stored results cannot be trusted and the skip is dropped.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.12 1.19.13   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 13 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log shows "D3DX preshader shadow (v1.19.13): on" and the 60-second shadow lines;
   0 unsafe and 0 safety failures; no crash.
