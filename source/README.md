# X3Perf 1.19.19: why the cached walk is rebuilt in battles (measurement)

Built from 1.19.16 (1.19.17 and 1.19.18's D3DX measurements not carried over). One change: a
measurement of the reasons for cache rebuild frames (`RebuildReasons`, built-in default 0, 1 in
this X3Perf.ini; src/census.inc). Nothing in the walk changes. ROADMAP.md R-6 step 1.

Why: in both overnight runs (overnight-1.19.5 and overnight-1.19.14, about 115 battles each) the
cached walk is used for 98% of frames when calm but only 41-42% at 800-1,000 objects and 15-19% at
1,200-1,500; the other frames rebuild the cache with a full walk (6.6-7.0 ms against 2.4-2.5 ms
cached). Battle walk time is 2.9-3.0 ms (median per battle) above the cached walk. The change
hooks' session totals say which hooks were involved (NodeDestroy, NodeCreateA, StartAnimB,
AttachToObjA, ListSort, DetachFromObj, AttachToParent) but not how they combine per frame.

What is recorded, once per second in X3Perf-rebuild.log (objects from the collision pass):
- full-walk frames, rebuild frames and the rebuild frames' average walk time;
- for 9 reason groups (anim, keyframe, create, attach, destroy, always, sort, forced, invalid):
  rebuild frames where the group was present, and where it was the only reason;
- relevant hook calls per group (how many changes a cheaper update would have to apply);
- every combination of groups seen, with its frame count (hex: bit k = group k).
Session totals every 60 s in X3Perf.log ("Rebuild reasons at").

Decision (written before the test, ROADMAP.md R-6 step 1):
- Go on to designing an incremental cache update: one group, or a combination of at most two,
  accounts for at least 50% of rebuild frames at 800+ objects (counting frames whose reasons all
  fall in it), so handling it would turn those frames into cached frames.
- Stop this approach: no combination of two groups covers 25% of rebuild frames at 800+ objects
  (the reasons are spread too widely for a narrow fix).
- Between the two: look at the combinations and the relevant-call counts before deciding.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.16 1.19.19   (instructions DIFFER: code added
   in the census check, the driver and the once-a-second log)
3. Test: load the test save, inject, hear "1 point 19 point 19 ready"; run x3perf.3mindelay.battle
   and let it finish. Exit the game.
   Pass: X3Perf.log has the "Rebuild reasons (v1.19.19): on" line and the 60-second "Rebuild
   reasons at" lines; X3Perf-rebuild.log has one row per second; 0 unsafe and 0 safety failures;
   skip differences 0; no crash; nothing looks wrong on screen.
