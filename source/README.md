# X3Perf 1.19.31: patch shadow, the patched-cache builder before going live (ROADMAP R-6 step 2b, second half; measurement only)

Built from 1.19.30. One change: the patched-cache builder, in shadow (src/patch_shadow.inc:
PcBuild, PcRelBuild, the watch list). Nothing the game runs changes; the real cache is still
rebuilt from the full walk.

Why: overnight-1.19.30 confirmed that a live patched frame (walk the touched roots, replay the
untouched cached roots, skip the rest) would cost about 2.9 ms instead of 7.8 ms per rebuild frame
at 800+ objects. Going live needs one more piece of new code: building the next cache without a
full walk. X3Perf's safety rules depend on it being right, above all the relevant set (each
cached node and its ancestors), which the change hooks use to decide whether a change makes the
cache dirty: an entry missing there could let a hook say "not dirty" and the cache miss work
without any check noticing. So the builder runs in shadow first and is compared with the full
rebuild on every compared rebuild frame.

What it does on each compared rebuild frame, after the full walk and before the real rebuild:
1. Assembles the cache a live patched frame would leave, root by root in the walk's own order:
   touched roots and watched roots take the nodes this walk recorded (a live frame walks them);
   other cached roots keep their cached nodes (a live frame replays them); every other root is
   skipped. Watched roots are roots seen doing work while neither touched nor cached (the one kind
   found by overnight-1.19.30); each is watched from its first sighting on (up to 256).
2. Builds that cache's relevant set: each cached node (flag 1) and its parent chain (flag 2), as
   the walker does with its stack (the two agree: StackCheck).
3. Times 1 and 2 together (`pc_build_ms`), the live cost of building the cache.
4. Checks, not timed: would the patched cache miss work (`pc_cover_bad`: a root not walked and
   not cached that did work, `pc_miss_new`; a replayed root whose cached nodes no longer cover
   its work, `pc_keep_bad`); and does its relevant set hold every entry of the full walk's set
   with at least the same flags (`pc_rel_bad`: frames where one is missing). `pc_miss_watch`
   counts roots the watch list caught (missed without it); `pw_watch_ms` is the full-walk time of
   watched roots. First cases in X3Perf-cache.log: PATCH-KEEP, PATCH-REL, PATCH-WATCH.

Why other state needs no check: the pending set keeps every node a patched frame does not see
(safe direction, more rebuilds); the tree set is not used (PendMode 1); key-search hint slots are
copied with their nodes and checked before use. The totals line every 60 s adds the builder's
counts. Frame times of this build are not comparable with other builds (the shadow work costs
time, the relevant-set comparison most).

This folder's X3Perf.ini keeps `WalkFallback=0` so the shadow sees every battle frame.

## Plan (written before the test)

Goal: prove the code that builds the next cache without a full walk before any frame uses it.

Hypothesis: the patched cache covers every root's work except first sightings of the known kind
(roots that restart work by themselves), which the watch list then catches; its relevant set
holds every entry of the full walk's set; building it costs well under 1 ms.

Decision (short check, then a one-hour run with the rules below; seconds binned by
collide_objects_avg; estimate = pw_touched_ms + pw_watch_ms + walk_ms_cached_avg + pc_build_ms +
ps_ms_avg, against walk_ms_full_avg):
- **Confirm (build 1.19.32: patched frames live behind a setting, the full walk kept as the check
  every SafetyEvery frames):** at 800+ objects, no frame with pc_rel_bad and none with
  pc_keep_bad; frames that would miss work (pc_cover_bad) at most 0.1% of compared rebuild frames
  after the first 10 minutes; pc_build_ms at most 1.0 ms; the estimate at most half of the full
  walk; all safety counters 0.
- **Stop and fix:** any pc_rel_bad or pc_keep_bad frame: the PATCH-REL / PATCH-KEEP lines show
  which entry or root; fix the builder and test again before going live.
- **Reject (the walk fallback stays as it is):** the estimate over half of the full walk with the
  builder's cost included, or misses of a new kind the watch list cannot catch.

Is one hour enough? (as for overnight-1.19.30): at least 10,000 compared rebuild frames at 800+
objects, pc_frames at least 90% of them, and no result within 20% of a limit; otherwise run
overnight.

Check on the laptop (short, before the one-hour run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  C:\X3Logs\X3Perf\compare.bat 1.19.30 1.19.31   (instructions
   DIFFER: the builder, the comparison, 8 log columns, version text)
3. Test: load X01, inject, hear "1 point 19 point 31 ready". Run x3perf.3mindelay.battle and let
   it finish. Exit the game.
   Pass: the pc_ columns filled in battle (pc_frames close to ps_compared); pc_rel_bad and
   pc_keep_bad 0; ps2/ps3 and pw_ results as in 1.19.30; 0 unsafe and 0 safety failures; no crash.

Result: (after the test)
