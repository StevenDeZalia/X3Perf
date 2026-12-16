# X3Perf 1.19.17: EvaluateAssignment measurement

Built from 1.19.16. One change, measurement only: CEffect::EvaluateAssignment is hot-patched and
counted (D3DXAssignMeasure=1; off by default, on in this build's ini). ROADMAP.md R-1 step 4.

Why: the preshader interpreter runs about twice per EvaluatePreShader call; the other runs (about
640 per battle frame in 1.19.12) come from EvaluateAssignment, which computes state and parameter
expressions. Like EvaluatePreShader, it only unpacks inputs that changed but always runs the
interpreter (Ghidra). The 1.18 profile sampled it more in calm (676 samples) than in battle (26).

What it logs:
- X3Perf-preskip.log, four new columns per second: assign_runs, assign_unchanged (no input newer
  than the pass's last run), assign_noinputs (expressions without inputs), assign_ms_per_frame
  (time in EvaluateAssignment, D3DX included).
- X3Perf.log every 60 s: "D3DX EvaluateAssignment at ...": session totals and each caller (its
  return address in d3dx9_37.dll, as an RVA for Ghidra) with runs, unchanged, no inputs, ms.
The game's results are not changed. The preshader skip stays on by default.

Decision (written before the test, ROADMAP.md R-1 step 4):
- Go on to a shadow check (as 1.19.13) if runs with no changed input or no inputs make up at least
  25% of EvaluateAssignment runs and the projected saving is at least 0.05 ms per frame (calm or
  battle).
- Drop step 4 if under 10%, or the projected saving is under 0.02 ms per frame.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.16 1.19.17   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 17 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log shows "D3DX EvaluateAssignment measurement (v1.19.17): on" and the 60-second
   "D3DX EvaluateAssignment at" lines; skip differences 0; 0 unsafe and 0 safety failures; no
   crash.
