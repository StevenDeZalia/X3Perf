# X3Perf 1.19.27: the player build

The code of 1.19.24 (the base: 1.19.22 plus the walk fallback, on by default) with player-ready
settings, for the first download on GitHub Releases. One change from 1.19.24: the settings in
X3Perf.ini (`WalkFallbackAB=0`: the automatic fallback on / off switching used for 1.19.24's short
check is off). Only the version text differs in the code (log headers, system summary, the "ready"
announcement). New files for players: QUICKSTART.txt (what it is, how to use it, links back to the
project and its Releases page), "Get updates.url" (opens the Releases page) and LICENSE (MIT).

Every other setting is unchanged from 1.19.24, the tested configuration (all features at their
tested defaults; logs as before; SystemInfo=1).

The release zip (made after sealing): X3Perf-1.19.27.zip with X3Perf.dll, X3PerfInject.exe,
X3Perf.ini, HOTKEYS.txt, QUICKSTART.txt, "Get updates.url", LICENSE and SHA256SUMS.txt.

Check on the laptop (short):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.24 1.19.27   (expected: instructions the same;
   only the version text in .rdata differs)
3. Test: load the test save, inject, hear "1 point 19 point 27 ready". Run x3perf.3mindelay.battle
   and let it finish. Exit the game.
   Pass: "# walk fallback (v1.19.24): on; ... A/B every 0 s" and no "walk fallback ON / OFF"
   switching lines; fallback entries only in the battle; 0 unsafe and 0 safety failures; skip
   differences 0; D3DX cache 0 mismatches; no crash.
