# X3Perf 1.15.2: overnight battle A/B

Same as 1.15.1 (collision pair skipping with prefetch, 0 unsafe so far, 3-12% faster collision pass).
New: ColABSeconds (210 in this folder's ini) switches Collision on <-> off by itself every 210 s,
so an unattended night gives many on/off comparisons. The Ctrl+Shift+F12 hotkey still works.

Overnight procedure:
1. build.bat, start the game, load the pre-battle save (home sector, standing still, no SETA).
2. Inject X3Perf (this folder). Hear "X 3 Perf 1 point 15 point 2 ready".
3. Script editor: run x3perf.battleloop once (select, press r). It writes "X3Perf battle loop
   round N" to the logbook: every 10 minutes a battle 20 km above you (5 Titans vs 2 K + 1 J),
   after 5 minutes any survivors are removed without explosions, then 5 quiet minutes; 96 rounds
   (16 hours), then it stops.
4. Leave the game in front (don't alt-tab), don't move. In the morning, exit without saving (or
   save to slot 9 only).
