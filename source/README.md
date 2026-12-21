# X3Perf 1.19.25: patch shadow (ROADMAP R-6 step 2, measurement only)

Built from 1.19.24 (the base: 1.19.22 plus the walk fallback, on by default). One change: the
patch shadow (`PatchShadow`, built-in default 0, 1 in this folder's X3Perf.ini; new file
src/patch_shadow.inc, records in src/change_hooks.inc, calls in src/driver.inc and
src/census.inc). Nothing the game runs changes.

Why: in battle most frames rebuild the cache with a full walk. 1.19.19 found that new objects,
destroyed objects and root-list sorts cause 99.8% of rebuilds. Step 2 would apply those changes to
the cache directly instead of rebuilding it. Before building that, this shadow measures whether it
would give the right cache, and how long it would take.

What it does, on every frame that rebuilds the cache while the old cache is valid:
1. The change hooks record, for every call that marks the cache dirty, the root of the node
   (looked up at the time of the call, and again at the next frame for nodes that may have moved),
   plus every destroyed node. A dirty call without a node (ObjectDestroy) makes the frame
   "unlocalized".
2. Before the walk (not counted in the walk time): only the roots that a change touched are
   re-walked without running anything, in the walker's order, keeping the active nodes. Every
   other root keeps its cached nodes. Destroyed roots get no nodes. The time is measured.
3. After the full walk, before the cache is rebuilt from it: root by root, every node that did work
   must be in the prediction, in order (extra nodes are allowed, as in the cache, because the
   cached walk checks each node's activity). Also checked: roots with work that nothing predicted,
   predicted roots that did no work, the order of the cached roots, and whether each new root
   would be placed before the right cached root (following its list).

Not compared: frames with an unlocalized change, frames after a cached frame fell back (cause not
recorded), frames with a change during the walk, frames over a record limit or unreadable.

Logs: 16 new columns at the end of each X3Perf.log row: patch_shadow, ps_rebuilds, ps_compared,
ps_exact, ps_skip_unlocalized, ps_skip_fell_back, ps_skip_walk_change, ps_skip_other,
ps_bad_untouched, ps_bad_rewalked, ps_bad_roots, ps_bad_order (frames per second),
ps_touched_roots_avg, ps_visits_avg, ps_ms_avg (per predicted frame) and ps_walk_ms_avg (full walk
of the compared frames); totals every 60 s ("# patch shadow at"); the first 60 mismatches in
X3Perf-cache.log ("PATCH-MISS").

This folder's X3Perf.ini sets `WalkFallback=0` so that every battle frame runs the cached walk and
the shadow sees every rebuild frame. Frame times of this build are not comparable with other
builds (the dry walks cost time, and the fallback is off).

Decision (ROADMAP R-6 step 2, written before the test; decided by an overnight run, seconds binned
by collide_objects_avg; exact share = ps_exact / ps_rebuilds, so frames not compared count as not
exact):
- Build step 2b (use the patched cache): at 800+ objects the exact share is at least 50% and the
  prediction costs at most 1.5 ms per frame on average (ps_ms_avg), so a patched frame (cached walk
  ~2.5 ms plus the prediction) stays well under the game's own walk (~5.5-6 ms in battle).
- Reject this approach: exact share under 25% at 800+ objects, or the prediction costs 3 ms or more
  (no gain over the walk fallback).
- In between: decide from the reasons (which misses and which skips dominate) whether a narrower
  step 2 is worth a build.
- In every case all safety counters stay 0 (the shadow must not disturb the cache).

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.24 1.19.25   (instructions DIFFER: the patch
   shadow and its records in the change hooks, 16 log columns, version text)
3. Test: load the test save, inject, hear "1 point 19 point 25 ready". Run x3perf.3mindelay.battle
   and let it finish. Exit the game.
   Pass: "# patch shadow (v1.19.25): on" at the top of X3Perf.log and a "patch shadow at" line every
   60 s; ps_rebuilds and ps_compared above 0 in battle; 0 unsafe and 0 safety failures; skip
   differences 0; no crash.
