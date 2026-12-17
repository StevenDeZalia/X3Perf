# X3Perf 1.19.23: all-features A/B (whole-mod gain against the unmodified game)

Built from 1.19.22 (the base: 1.19.16 plus the system summary). One change: `AllABSeconds=N`
(built-in default 0; 60 in this folder's X3Perf.ini for the short check) switches all of X3Perf's
speed-ups to the game's own code every N seconds and back, so one run measures the whole gain
against the unmodified game, matched by object count.

OFF phase: walk ORIGINAL (the game's walk), rotation maths x87 (the game's function), key search
and millisecond loop original, collision off (the game's pass), controller check off, D3DX lookup
cache bypassed, preshader skip off. ON phase: everything back as set in the ini. Every one of
these switches was already used at runtime (hotkeys, ColABSeconds, D3DXPreSkipAB); the D3DX
cache keeps purging released effects while bypassed, so turning it back on is safe. The hooks
stay installed in the OFF phase, so their small pass-through cost remains and the measured gain
is slightly understated. Switches are silent and logged in X3Perf.log ("all features OFF / ON");
the per-second rows show the phase in the mode column (ORIGINAL = off, CACHED = on).

Why: the gains so far were measured one feature at a time (walk 1.9.8, collision 1.18.2,
preshader skip overnight-1.19.14). Their combination against the unmodified game has never been
measured in one run; the README's headline (~+20% fps calm, an estimated +11-13% in big battles)
is partly an estimate.

What the overnight run (AllABSeconds=210) will report, decided before the run: frame time ON vs
OFF matched by 100-object bins (calm and each battle bin), the first 5 s after each switch left
out (the cache rebuilds after switching ON), plus walk and collision time per phase. It is a
measurement, so there is no keep / reject decision; the result replaces the estimates in
PERFORMANCE.md and README.md.

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.22 1.19.23   (instructions DIFFER: the A/B
   controller in the driver and a bypass flag in the D3DX cache)
3. Test: load the test save, inject, hear "1 point 19 point 23 ready". Run
   x3perf.3mindelay.battle and let it finish (about 7 minutes: several 60 s phases, calm and in
   battle). Exit the game.
   Pass: X3Perf.log has "all features OFF" / "ON" lines every 60 s and the rows alternate
   ORIGINAL / CACHED; nothing looks wrong on screen at the switches; 0 unsafe and 0 safety
   failures; D3DX cache mismatches 0; skip differences 0; no crash.
