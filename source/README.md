# X3Perf 1.19.30: patch shadow, the measurements before using the patched cache (ROADMAP R-6 step 2b, second half, preparation; measurement only)

Built from 1.19.29. One change: two measurements in the patch shadow (src/patch_shadow.inc:
PsMissingDetail, PsTimeRoot; the per-root timer in TopLevelVisit, src/cached_walk.inc). Nothing
the game runs changes.

Why: overnight-1.19.29 confirmed the prediction (99.69% exact at 800+ objects, 0.23 ms). Using it
live is simpler than the shadow: the game's driver still visits the roots in list order, so a
patched frame only has to walk the roots a recorded change touched, replay the cached nodes of the
untouched cached roots, and skip every other root. The root order and list prediction are then
not needed at all. Two questions decide whether that is safe and worth it:

1. **Roots that did work but were neither touched nor cached** ("root with work not predicted":
   346 of ~298,000 compared frames overnight). A patched frame would skip such a root, so its work
   would be missed until a later check caught it. The overnight's detail lines ran out before any
   of these were described. Now every one gets a `PATCH-MISSING` line in X3Perf-cache.log (up to
   300 per session): the root, its list and scene, how many nodes did work, the frame it was last
   in a cache (or never), the records of this frame and how many of them are inside this root now
   (and which root one of them resolved to at the start of the frame), the number of touched
   roots, and a few raw fields of its first active node.
2. **What a patched frame would cost.** On each predicted rebuild frame the full walk is timed per
   root and summed by kind: touched roots (`pw_touched_ms`), cached and untouched roots
   (`pw_cached_ms`) and all other roots (`pw_other_ms`), with `pw_frames` the frames timed. A
   patched frame would cost about `pw_touched_ms` plus a cached replay of the cached roots
   (measured on cached frames) plus the prediction; the full walk costs the sum of the three.

The totals line every 60 s ends with the number of such roots. The timer runs only on predicted
rebuild frames (one timestamp pair per root visited), so frame times of this build are not
comparable with other builds, as before.

This folder's X3Perf.ini keeps `WalkFallback=0` so the shadow sees every battle frame.

## Plan (written before the test)

Goal: know, before anything changes what the game runs, whether a patched frame can be made safe
and how much it would save.

Hypothesis: the roots that did work without being touched or cached come from a small number of
causes that X3Perf can record or detect cheaply (for example a change whose node was attached to
another root later in the frame), and most of a rebuild frame's walk time is spent in roots that
did no work.

Decision (overnight run on the laptop; seconds binned by collide_objects_avg):
- **Confirm (build 1.19.31: patched frames live behind a setting, with checks):** every
  PATCH-MISSING line falls into a cause that can be recorded or detected cheaply, and at 800+
  objects the estimated patched walk (pw_touched_ms plus the cached-frame walk time) is at most
  half of the full walk (pw_touched_ms + pw_cached_ms + pw_other_ms).
- **Reject (step 2b stops; the walk fallback stays as it is):** missing roots with no visible
  cause, or an estimated saving under 1 ms per rebuild frame at 800+ objects.
- **In between:** decide from the PATCH-MISSING lines.
- In every case all safety counters stay 0.

Check on the laptop (short, before the overnight run):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  C:\X3Logs\X3Perf\compare.bat 1.19.29 1.19.30   (instructions
   DIFFER: the timer, the missing-root lines, 4 log columns, version text)
3. Test: load X01, inject, hear "1 point 19 point 30 ready". Run x3perf.3mindelay.battle and let
   it finish. Exit the game.
   Pass: the four pw_ columns filled in battle; PATCH-MISSING lines if any such roots occur; the
   ps2/ps3 results as in 1.19.29; 0 unsafe and 0 safety failures; skip differences 0; no crash.

Result: (after the test)
