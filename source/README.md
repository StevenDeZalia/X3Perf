# X3Perf 1.14: shadow pair filter for the collision pass

Game behaviour as 1.12/1.13 (Create: on, Pending: new). Profiler and D3DX counters off.

The collision pass (0x45DC90) checks every object against the objects of the lists it pairs with,
~10 ns per pair: ~0.9 ms per calm frame, up to ~4 ms in battles. Almost all pairs are far apart
and rejected. 1.14 predicts, for each pair, "the game will certainly reject this pair without
doing anything" using the game's own tests (read from its code), and checks that prediction:

- model_unsafe: the game ran its accept path for a pair we predicted as a reject. Must stay 0.
- snap_unsafe: a copy of all objects taken when the pass starts (what 1.15 would use to skip
  pairs quickly) predicted a reject but the live values did not. Must stay 0.
- pred_reject_geometry / pred_reject_flags / pred_none: how many pairs 1.15 could skip.

The shadow check runs on every 8th collision call (ColShadowEvery) because it is slow; the other
calls are timed normally (collide_ms_per_call). Nothing in the game changes.

On load: "X 3 Perf 1 point 14 ready. ... Collision shadow on."

Test (stay put, same view): pre-battle save, wait ~1 minute, run x3perf.battle once, ~2 minutes.
A second run (or a fight elsewhere, docking, a gate jump) adds confidence.
