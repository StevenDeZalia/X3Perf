# X3Perf 1.19.11: larger D3DX lookup cache tables

Built from 1.19.10. One change: the D3DX lookup cache's two tables grow from 1,024 to 8,192
slots each, searched up to 32 slots deep instead of 8 (`src\d3dx_cache.inc`, about 0.7 MB).
The 60-second "D3DX cache" line in X3Perf.log now also says how many entries each table holds.

Why: 1.19.10's test (2026-12-15) was exact (262,446 checks, 0 mismatches) and cut the per-call
time of GetParameterByName("g_TexMatrix") by 68% and D3DX's internal name searches from 843 to
11 per battle frame. But the game uses one effect per material, ~1,300 cache entries by a battle,
and with 1,024 slots and 8 probes 1.7 million lookups found no free slot ("table full") and went
to D3DX uncached.

Expected: "table full" stays 0; the saving rises from ~0.08 to ~0.1 ms per battle frame.
Everything else as 1.19.10 (D3DXCache=1, every 64th answer checked; D3DXProfile=1 to measure).

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.10 1.19.11   (instructions differ slightly)
3. Test: load the test save, inject, hear "1 point 19 point 11 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: the "D3DX cache" lines show 0 mismatches and table full 0; 0 unsafe and 0 safety
   failures; no crash.
