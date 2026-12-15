# X3Perf 1.19.10: D3DX lookup cache

Built from 1.19.9. One change: a cache for three D3DX effect lookups the game repeats on every
draw, new file `src\d3dx_cache.inc`, switched by `D3DXCache` (1 in this build's ini, 0 as the
built-in default).

Why (1.19.9 profile, battle, 848 effect draws per frame):
- helper 0x4B9330: `GetParameterByName(effect, 0, "g_TexMatrix")` (a name lookup inside D3DX)
  and `IsParameterUsed(effect, parameter, technique)` on every draw: ~0.14 ms per battle frame;
- mesh draw 0x4C0370: `GetTechniqueByName(effect, name)` on every draw: ~0.04 ms.
An effect's handles, and whether a parameter is used by a technique, are fixed when the effect is
compiled, so the answers never change for that effect.

How: entries 2 (Release), 9, 13 and 62 of d3dx9_37.dll's CEffect method table point at wrappers.
A repeat lookup (same effect, parent and full name, or same parameter and technique) is answered
from the cache. Every 64th cached answer is also asked of D3DX and compared (`D3DXCache=2`: every
one); any difference turns the cache off for the session and is logged. When an effect is
released (reference count 0) its entries are removed. Names longer than 47 characters are not
cached. Same checks against the game's DLL as the profile before anything is patched.

The D3DX profile stays on in this ini (`D3DXProfile=1`), so X3Perf-d3dx.log shows the change
directly: the three lookups should take a fraction of 1.19.9's time per call, and
FindValueByName (D3DX's internal name search) should drop by ~840 calls per battle frame.
Expected saving: ~0.15 ms per battle frame (too small to see in frame time; measured per call).

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.9 1.19.10   (instructions DIFFER: new code)
3. Test: load the test save, inject, hear "1 point 19 point 10 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log says "D3DX cache (v1.19.10): on" and its 60-second "D3DX cache" lines show
   hits and 0 mismatches; 0 unsafe and 0 safety failures; no crash; nothing looks different.
