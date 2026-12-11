# X3Perf 1.15.1: collision pair skipping (with prefetch)

1.15.1: 1.15 was correct but no faster (0.95-1.0 ms vs ~0.85 ms per calm pass): following the
live list one object at a time waits on memory. 1.15.1 prefetches the next 8 objects in the
copy's order so those waits overlap. Same checks and hotkeys as 1.15.

Game behaviour as 1.12 except the collision pass skips work it can prove is a plain reject.

1.14-1.14.2 checked, in shadow, a prediction for every object pair the collision pass (0x45DC90)
looks at: "the game will reject this pair without doing anything". Over ~550 M pairs in battles,
the game never acted on a pair predicted as a reject, and a copy of the objects taken when the pass
starts never disagreed with the live values in a way that mattered. 99% of pairs are such rejects.

1.15 uses it: at each pair, X3Perf walks the game's own list (live next pointers) and, using the
compact copy, skips pairs that are certain rejects; the first pair that needs the game is handed
to the game's code unchanged. Objects not in the copy are read live; after each handed pair both
objects are re-read. Every 64th pass runs as a shadow check (no skipping) so model_unsafe /
snap_unsafe / snap_unsafe_refresh keep being checked; they must stay 0.

Ctrl+Shift+F12 cycles Collision: on -> shadow -> off (A/B). Announced as "Collision: on/shadow/off".

Log (end of X3Perf.log lines): col_mode, skip_calls, skip_ms_per_call (time of a skipping pass,
including making the copy), pairs_skipped, pairs_handed, list_ends, resyncs, live_reads.
collide_ms_per_call = passes run the game's way (off mode); shadow_ms_per_call = shadow passes.

Test (stay put, same view):
1. Load the pre-battle save, wait ~1 minute (calm A/B: Ctrl+Shift+F12 twice -> "Collision: off",
   ~30 s, then once more -> "Collision: on").
2. Run x3perf.battle, ~2 minutes in "on".
3. Optional: reload, same battle with "Collision: off" for a direct comparison.
Watch for anything odd: ships passing through each other, missiles not hitting, docking trouble.
