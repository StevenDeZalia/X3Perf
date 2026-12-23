# X3Perf 1.19.29: patch shadow, root order without reading the lists (ROADMAP R-6 step 2b, first half; measurement only)

Built from 1.19.26 (1.19.24, the base, plus the patch shadow with the root lists). One change: the
shadow also predicts the roots' order without reading the root lists (src/patch_shadow.inc:
PsIncOrder, PsIncCheck; third result in PsCompare). Nothing the game runs changes.

Why: overnight-1.19.26 confirmed step 2a (99.75% of battle rebuild frames predicted exactly), but
90% of the prediction's 1.46 ms is the full read of ~12,100 listed roots, and it drifts up over a
night. Step 2b (use the patched cache) needs a cheaper way to the same order. This build measures
one before anything changes what the game runs; step 2b's second half, using the patched cache,
comes after.

How the cheaper order works (only on frames the shadow already predicts):
1. Start from the cached roots' order (the order of the last walk), list by list.
2. Each touched root with predicted work: it is in a list if its neighbours point back to it (the
   root lists are doubly linked: link +0, back link +4). If listed, follow its links to the next
   cached root that no change touched, or to the list's end (the node whose link is 0 is the list
   header + 4, which names the list); it goes just before that root, or at the end of that list.
   Several touched roots before the same place keep their list order. More than 256 links: fall
   back to the full read.
3. A list whose relevant order a sort changed (the ListSort wrapper now records the list) is read
   in full, as in 1.19.26.
4. Touched roots of the list after the scenes, and roots in no list, are handled as in 1.19.26.
The full read of 1.19.26 still runs, as the reference: each frame both orders are compared
(agreement), and each touched root's "in a list" verdict is checked against the full read.

Logs: 8 more columns at the end of each X3Perf.log row: ps3_exact, ps3_bad_order, ps3_agree
(frames where both orders are the same), ps3_fallback (frames that would need the full read),
ps3_member_bad (frames where a touched root's list membership disagrees with the full read),
ps3_sorted_lists, ps3_unknown_list (touched roots placed in a list that is not read) and
ps3_ms_avg (cost per predicted frame, the hash of cached roots included; fallback frames count
the full read too). The totals line every 60 s ends with the same results; the first 40 frames
where the orders differ are described in X3Perf-cache.log ("PATCH3-DIFF").

This folder's X3Perf.ini keeps `WalkFallback=0` (as 1.19.25 and 1.19.26) so the shadow sees every
battle frame. Frame times of this build are not comparable with other builds.

## Plan (written before the test)

Goal: the step 2a prediction at a cost low enough that the patched cache (step 2b, second half)
clearly beats both a rebuild (6.6-7 ms) and the game's own walk (5.5-6 ms in battle).

Hypothesis: root order changes between frames only where a change touched a root or a sort
changed a list, so the cached order plus local fixes gives the same order as the full read, at a
small fraction of its cost.

Decision (decided by an overnight run; seconds binned by collide_objects_avg; exact share =
ps3_exact / ps_rebuilds, frames not compared count as not exact; cost = ps_ms_avg + ps3_ms_avg):
- Confirm (step 2b, second half: use the patched cache, with the full walk kept as a checked
  fallback): at 800+ objects the ps3 exact share is at most 0.5 points below the ps2 exact share of
  the same run, ps3_member_bad is 0, and the cost is at most 0.5 ms per frame on average.
- Reject the incremental order (step 2b would use the full read, ~1.46 ms): ps3 exact share more
  than 5 points below ps2, or ps3_ms_avg 1.0 ms or more.
- In between: decide from the PATCH3-DIFF lines and the counters.
- In every case all safety counters stay 0.

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  C:\X3Logs\X3Perf\compare.bat 1.19.26 1.19.29   (instructions
   DIFFER: the incremental order, the sort record, 8 log columns, version text)
3. Test: load X01, inject, hear "1 point 19 point 29 ready". Run x3perf.3mindelay.battle and let
   it finish. Exit the game.
   Pass: "v1.19.29: the same order also without reading the lists" in the patch shadow line at the
   top of X3Perf.log; ps3_ columns filled in battle; ps3_agree close to the predicted frames;
   ps3_ms_avg well below ps2_list_ms_avg; ps3_member_bad 0; 0 unsafe and 0 safety failures; skip
   differences 0; no crash.

Short check, first build (laptop, 2026-12-23 15:04, 2.1 min, battle to 1,269 objects): at 800+
objects 2,529 rebuild frames, ps2 exact 99.84%, ps3 exact 99.76% (2 frames different: a root that
moved between the loose list and a scene list without a recorded change); orders agreed on 2,939
of 2,940 compared frames; no fallbacks; cost nodes 0.117 ms + incremental order 0.086 ms against
1.238 ms for the full read. ps3_member_bad counted 895 frames, but those were exactly the frames
with touched roots linked into a list the driver does not walk (ps2's "touched roots in no list"
896, ps3_unknown_list): the check compared the link test alone with the full read. Both orders
drop such roots, so it was the check, not the order. Fixed in this source (PsIncCheck compares
"placed in the order" with "found by the full read"); needs a rebuild and another short check.
Safety 0.

Result: (after the test)
