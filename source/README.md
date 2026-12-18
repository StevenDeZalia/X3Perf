# X3Perf 1.19.24: walk fallback in battle (ROADMAP R-6 step 1b)

Built from 1.19.22 (the base: 1.19.16 plus the system summary). One change: the walk fallback
(`WalkFallback`, built-in default 1; src/driver.inc, state in src/state.inc).

Why: overnight-1.19.23 measured X3Perf's walk slower than the game's own above about 950 objects
(1,000s 5.34 vs 5.18 ms, 1,400s 6.28 vs 5.37): most battle frames rebuild the cache, and a rebuild
frame (a full walk plus census, ~6.7-7 ms) costs more than the game's walk (~5.3 ms).

What it does: after every CACHED frame it notes whether the frame rebuilt. When at least
`WalkFallbackPct` % (63) of the last 30 CACHED frames rebuilt, the next `WalkFallbackHold` frames
(240, about 5 s in battle) run the game's own walk; then the cache is tried again. 63% is the
break-even share: a cached frame ~2.45 ms, a rebuild ~6.8 ms, the game's walk ~5.2 ms. Calm frames
rebuild about 1% of the time, so the fallback should never start when calm. While it runs, the log
rows show mode ORIGINAL; three new columns at the end of each X3Perf.log row: walk_fallback (the
setting, 0/1), walk_fallback_frames, walk_fallback_entries; totals every 60 s ("walk fallback at").
`WalkFallbackAB=N` switches the fallback on and off every N s for a matched A/B (60 in this
folder's X3Perf.ini for the short check; 210 for the overnight run).

Decision (ROADMAP R-6 step 1b, written before the test; decided by an overnight A/B):
- Keep (on by default): with the fallback on, the walk at 1,000+ objects is no slower than the
  game's own walk (overnight-1.19.23: ~5.2-5.4 ms) and battle frame time at 1,000+ objects is lower
  than with it off, matched by object count; calm frame time unchanged and no fallback when calm;
  all safety counters 0.
- Reject: the battle walk is still slower than the game's, or calm frames lose the cache.

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.22 1.19.24   (instructions DIFFER: the fallback
   in the driver, three log columns)
3. Test: load the test save, inject, hear "1 point 19 point 24 ready". Run x3perf.3mindelay.battle
   and let it finish. Exit the game.
   Pass: "walk fallback ON / OFF" lines every 60 s; fallback entries only in battle (none in the
   calm minutes), rows with mode ORIGINAL during them; nothing looks wrong on screen when it
   switches; 0 unsafe and 0 safety failures; skip differences 0; no crash.
