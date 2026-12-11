# X3Perf 1.17: trusted-order collision skipping

1.16-1.16.2 checked ~3.1 billion objects in the collision pass against the order of a copy taken at
the start of the pass: no object was ever removed or reordered during a pass; new objects were only
added at a list's tail. 1.17 uses that: from the game's current object, X3Perf runs through the
copy's array (no pointer chasing) and stops at the first pair the game must look at.

Safety checks on the way (each one read): the handed-over object's live "prev" must be the copy's
previous object; at a list's end, the header's tail-pred must be unchanged and the last object's
live "next" must be the end marker. If any check fails, or an object is not in the copy, it falls
back to the 1.15.1 live walk. Every 64th pass is a shadow pass (model / copy / refresh / order
checks). Skipping is used at all object counts (ColSkipMinObjects=0).

Ctrl+Shift+F12 cycles Collision: on -> shadow -> off (A/B).
New log columns (end): trusted_skips, fallbacks, fallback_prev, fallback_tail.

On load: "X 3 Perf 1 point 17 ready. ... Collision: on."
Test (stay put): pre-battle save; calm ~30 s on, ~30 s off (F12 twice), on again (F12 once);
x3perf.battle; during the battle ~30 s off and back on. Watch for oddities.
