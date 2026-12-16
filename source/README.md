# X3Perf 1.19.16: GetTechniqueByName out of the lookup cache

Built from 1.19.15. One change: the D3DX lookup cache (D3DXCache, src/d3dx_cache.inc) no longer
hooks CEffect::GetTechniqueByName (method-table entry 13); the game's calls go straight to D3DX
again. GetParameterByName and IsParameterUsed are still cached. ROADMAP.md R-1 step 1b.

Why: 1.19.11 measured the cache's answer for GetTechniqueByName at 0.060 us against D3DX's own
0.046 us, so caching it cost time.

Decision (written before the test, ROADMAP.md R-1 step 1b):
- Keep: test clean (0 cache mismatches, 0 skip differences, safety 0). The saving is too small
  to see in frame time (~848 calls per battle frame x 0.014 us = ~0.01 ms), so frame time is not
  a condition.
- Reject: any problem.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.15 1.19.16   (instructions DIFFER: code
   removed from the cache)
3. Test: load the test save, inject, hear "1 point 19 point 16 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log shows the 60-second "D3DX cache" lines with mismatches 0 and the "D3DX
   preshader skip" lines with differences 0; 0 unsafe and 0 safety failures; no crash; nothing
   looks wrong on screen.
