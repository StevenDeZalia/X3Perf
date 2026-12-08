# X3Perf 1.7.4: CACHE-COMPARE with smarter animation-start rule (game unchanged)

1.7.3 (X01, docking, 3 min): the ListSort hook worked (0 UNCOVERED; the sort changed the
order of relevant nodes in only 18 of 7,884 calls). After the first minute ~99% of frames
could have used the cache. In the first minute after loading, though, script commands
(caller 0x495E01) started ~19,000 animations whose nodes are stopped again immediately
(flags 0x211 right after: they never do any work), so only ~50% of those frames were usable.

Changes from 1.7.3 (tagged "v1.7.4" in X3Perf.cpp):
- StartAnimA / StartAnimB are wrapped: the check runs after the game's own start. Only a
  node that is then active and not yet cached marks the cache dirty. (The "stopped" flag
  0x200 is cleared only by these two functions, checked in the disassembly.)
- A node that starts active while not in the scene tree is remembered with its parent chain
  (the "pending" set). Attaching / detaching / destroying such a node also marks dirty, so a
  model prepared off-screen and attached later is still caught.
- The 60-second summary shows: new active starts, already cached, stopped at once, pending.

Build: `build.bat`. On load: "X 3 Perf 1 point 7 point 4 ready".
Must stay 0: uncovered_frames, stack_mismatches, parent_mismatches.
