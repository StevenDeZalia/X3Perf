# X3Perf 1.19.12: preshader measurement (BeginPass)

Built from 1.19.11. One change, measurement only: the D3DX profile also hooks
CEffect::EvaluatePreShader (5-byte hot-patch entry, checked like the others).

Why: in battle BeginPass costs 1.2-1.4 ms per frame (1.19.9-1.19.11). Ghidra's decompile of
d3dx9_37 (Microsoft symbols) shows BeginPass marks the pass's vertex and pixel shaders as changed
on every draw, so the preshader interpreter runs on every draw (~2 per draw). EvaluatePreShader
only unpacks inputs whose change stamp is newer than the pass's last run, but then always runs
the whole interpreter. A run where no input changed recomputes the values it produced last time.

What it adds to X3Perf-d3dx.log (per second):
- EvaluatePreShader_calls / _ms: preshader runs and their time (interpreter included);
- EvaluatePreShader_same: runs where none of the preshader's inputs changed since the pass last
  ran: the upper bound of runs that skipping could save;
- EvalPreNoInputs_calls: runs of preshaders that have no inputs at all.
X3Perf.log also says once which state manager the game gave its effects (00562084 = the game's
filtering manager, which already skips unchanged states, textures and shader constants).

Nothing changes in how the game runs; the lookup cache (1.19.10/11) stays on.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.11 1.19.12   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 12 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log shows the profile on and a "D3DX state manager" line; 0 unsafe and
   0 safety failures; no crash.
