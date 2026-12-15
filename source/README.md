# X3Perf 1.19.14: preshader skip

Built from 1.19.13. One change: the preshader skip (D3DXPreSkip=1; off by default, on in this
build's ini). ROADMAP.md R-1 step 2c.

Why: D3DX re-runs every preshader on every draw. In battle 54-57% of those runs have no input
changed since the pass last ran (1.19.12, 1.19.13), costing about 0.4-0.46 ms per battle frame in
EvaluatePreShader. 1.19.13 compared the outputs of 1,993,100 such runs before and after: always
identical (control: 29% of changed-input runs differed, so the comparison works).

What it does:
- EvaluatePreShader now has its own hook (src/d3dx_preskip.inc), separate from the D3DX profile.
  A run whose inputs did not change returns at once; the previous outputs stay in place.
- Every 64th skippable run still runs, with its outputs compared before and after. Any
  difference turns the skip off for the session and is logged in X3Perf.log.
- A/B: D3DXPreSkipAB=30 switches the skip on and off every 30 seconds, so on and off are
  measured in the same session against the same battle.
- The D3DX profile and the shadow are off in this ini, so the A/B is not distorted by them.

Logs:
- X3Perf-preskip.log, one row per second: skip_on, preshader runs, unchanged, skipped, checked,
  check differences, and eval_ms_per_frame (time in EvaluatePreShader including the hook).
- X3Perf.log every 60 s: "D3DX preshader skip at ...": skipped, checked, differences.

Decision (written before the test, ROADMAP.md R-1):
- Confirm: 0 check differences, and EvaluatePreShader time with the skip on at least 0.1 ms per
  battle frame lower than off (matched by object count). Frame time matched by object count is
  reported too (expected within noise at this size).
- Reject: any check difference, or a saving under 0.05 ms per battle frame.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.13 1.19.14   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 14 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Please keep the game in front (no alt-tab) until
   the battle ends. Exit the game.
   Pass: X3Perf.log shows "D3DX preshader skip (v1.19.14): on" and the 60-second skip lines with
   differences 0; 0 unsafe and 0 safety failures; no crash; nothing looks wrong on screen.
