# X3Perf 1.19.15: preshader skip on by default

Built from 1.19.14. One code change: the built-in default of D3DXPreSkip is now 1 (on), so the
preshader skip runs even without an ini entry. ROADMAP.md R-1 step 2e.

Why: overnight-1.19.14 (17.8 h, 121 battles): 151 million preshader runs skipped, 2,404,099
checked, 0 differences; battle frames 0.35 ms (1.9%) faster with the skip on, matched by object
count; all safety counters 0.

This build's X3Perf.ini: D3DXPreSkip=1 with no A/B switching (D3DXPreSkipAB=0), and the D3DX
import counter off (D3DXCount=0, measurement only). Everything else as 1.19.14.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.14 1.19.15   (instructions DIFFER only in the
   default value pushed for D3DXPreSkip: push 0 -> push 1, plus the version text)
3. Test: load the test save, inject, hear "1 point 19 point 15 ready"; stand still ~3 minutes,
   then run x3perf.battle and let it finish. Exit the game.
   Pass: X3Perf.log shows "D3DX preshader skip (v1.19.15): on" and the 60-second skip lines with
   differences 0 (always "on", no A/B phases); 0 unsafe and 0 safety failures; no crash; nothing
   looks wrong on screen.
