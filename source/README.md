# X3Perf 1.19.26: patch shadow with the root lists (ROADMAP R-6 step 2a, measurement only)

Built from 1.19.25 (1.19.24, the base, plus the 1.19.25 patch shadow). One change: the shadow's
prediction also reads the root lists (src/patch_shadow.inc: PsReadLists, PsBuildOrder; second
result in PsCompare). Nothing the game runs changes.

Why: overnight-1.19.25 showed that re-walking only the touched roots always gives the right nodes
(0 misses in 299,653 frames) and costs ~0.18 ms, but only 39.7% of battle rebuild frames were
exactly right: new roots that are not in a root list yet were predicted to do work, and the cached
roots changed order. Both are about the root lists, which the shadow did not read.

What it adds, on every frame the shadow predicts (after the dry walks, timed apart):
1. Read the driver's root lists in its order: the loose list, then for each scene its list at +8
   and its list at +0x1C (the same lists and end rule as the walker's loops).
2. Predicted order of the roots with work: the listed roots in that order, keeping a root if it was
   touched and has predicted nodes, or was cached and not touched; then the cached roots of the
   list after the scenes (not read), in cached order. Touched roots with predicted nodes that are
   in no list are dropped (counted).
3. After the full walk: exact (step 2a) if every root's nodes are covered as in 1.19.25 and the
   walk's roots with work appear in the predicted order (extra predicted roots allowed, because
   their nodes are checked and skipped).

The 1.19.25 result is still computed and logged unchanged, for comparison.

Logs: 6 more columns at the end of each X3Perf.log row: ps2_exact, ps2_bad_order,
ps2_list0_frames (frames with a root of the list after the scenes), ps2_listed_roots_avg,
ps2_list_ms_avg (the list read and order, per predicted frame) and ps2_unlisted_avg; the totals
line every 60 s ends with the step 2a results; the first 60 misses in X3Perf-cache.log
("PATCH2-MISS", with the root's list and whether it was touched or cached).

This folder's X3Perf.ini keeps `WalkFallback=0` so the shadow sees every battle frame. Frame times
of this build are not comparable with other builds.

Decision (ROADMAP R-6 step 2a, written before the test; decided by an overnight run, seconds binned
by collide_objects_avg; exact share = ps2_exact / ps_rebuilds, so frames not compared count as not
exact; cost = ps_ms_avg + ps2_list_ms_avg):
- Build step 2b (use the patched cache): at 800+ objects the exact share is at least 50% and the
  cost is at most 1.5 ms per frame on average.
- Reject this approach: exact share under 25% at 800+ objects, or the cost is 3 ms or more (the
  walk fallback stays).
- In between: decide from the reasons in the PATCH2-MISS lines and the counters.
- In every case all safety counters stay 0.

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.25 1.19.26   (instructions DIFFER: the list read
   and the second result in the patch shadow, 6 log columns, version text)
3. Test: load the test save, inject, hear "1 point 19 point 26 ready". Run x3perf.3mindelay.battle
   and let it finish. Exit the game.
   Pass: "v1.19.26: root order and membership" in the patch shadow line at the top of X3Perf.log,
   ps2_ columns filled in battle, ps2_exact well above ps_exact in battle, 0 unsafe and 0 safety failures, skip
   differences 0, no crash.
