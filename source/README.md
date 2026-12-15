# X3Perf 1.19.9: D3DX profile (measurement build)

Built from 1.19.8. One change: a measurement-only D3DX profile, new file `src\d3dx_profile.inc`.
Switched by `D3DXProfile` in X3Perf.ini: on (1) in this build's ini, off (0) as the built-in
default. `D3DXCount=1` is also on in this ini, so the maths imports are counted (collide log).

What it measures (X3Perf-d3dx.log):
- One row per second: calls and milliseconds per frame for 23 D3DX effect methods the game
  calls (SetInt, SetFloat, SetVector, SetMatrix, SetTexture, GetTechniqueByName,
  SetTechnique, Begin, BeginPass, CommitChanges, ApplyParameterBlock, ...), for the preshader
  interpreter (FXLExecutePreSortVM) and for the parameter-name lookup (FindValueByName), plus
  frames and average collision objects (to tell calm from battle).
- For the setters (SetMatrix, SetMatrixTranspose, SetVector, SetFloatArray, SetValue, SetInt,
  SetFloat, SetBool, SetTexture): how many calls set the same value again. D3DX skips unchanged
  integers and floats itself, but not matrices, vectors or arrays, which mark everything that
  depends on them (preshaders) for re-evaluation (Ghidra decompile of d3dx9_37 with Microsoft's
  symbols, 2026-12-15). A high count would point to a cache that skips repeated sets.
- Every 60 s: the call sites (addresses in X3TC.exe) with the most time.
Times are inclusive: ApplyParameterBlock includes preshader runs and the game's own state
callbacks. The profile itself costs two time-stamp reads per call.

How: the 23 method-table entries of d3dx9_37.dll's CEffect point at wrappers with the same
signature; the preshader interpreter and FindValueByName get a 5-byte jump at their hot-patch
entry. Everything is checked first (module size, each table entry, entry bytes) against the
game's d3dx9_37.dll; any difference turns the profile off and the log says why. Names and
addresses come from Microsoft's public symbols for this exact DLL.

Why: the 1.18 battle profile put ~1 ms per battle frame in D3DX: preshader interpreter 24%,
maths ~30%, effect bookkeeping ~30%, name lookups ~6% (names from d3dx9_37.pdb, 2026-12-15).
This build counts how often each runs and who calls it, before anything is changed.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.8 1.19.9   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 9 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log says "D3DX profile (v1.19.9): on", X3Perf-d3dx.log has rows and site
   lists, 0 unsafe and 0 safety failures, no crash.
