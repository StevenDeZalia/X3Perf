# X3Perf 1.16.2: do the collision lists change during a pass? (order shadow, fuller details)

1.16.2: as 1.16.1, with separate detail limits so rare cases are not crowded out by tail additions.
1.16.1: same as 1.16, with more detail in the ORDER lines (outer object's list and index, the new
object's neighbours, list header now and at the copy).

Test build, measurement only: the game behaves as in 1.12 (no collision skipping in this build's
ini: ColMode=1 shadow, every 2nd pass checked; costs some fps in battles).

Why: 1.15.x skips collision pairs but still follows the game's list one object at a time, which is
most of the cost. A much faster version would trust the order of the copy taken at the start of
the pass. That is only safe if the 32 object lists don't change during a pass, or change only in
ways that are cheap to see (objects added at the tail, which the list header shows). 1.16 checks
at every pair whether the game is on the object the copy's order predicts, and counts:

- order_match: as predicted.
- order_new_at_tail / order_new_elsewhere: an object not in the copy (added during the pass).
- order_skipped_copy: copy objects the game no longer visits (removed during the pass).
- order_backwards / order_other_list / order_loop_start_miss: anything else.
The first 150 differences are described in X3Perf-collide.log ("ORDER ..." lines).
The 1.14 checks (model / copy / refresh unsafe) run too and must stay 0.

On load: "X 3 Perf 1 point 16 point 2 ready. ... Collision: shadow."
Test (stay put, same view): pre-battle save, ~1 minute calm, x3perf.battle, ~2 minutes.
