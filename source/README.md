# X3Perf 1.7.3: CACHE-COMPARE with the sort hook (game unchanged)

1.7.2's writer trace found the code that reorders nodes without the hooked functions:
`0x47D250`, called once per scene object per frame (from 0x47F0E9), re-sorts the object's
root-node list by a distance / level-of-detail value (+0x120) with an inline bubble sort.
Every WRITE-HIT came from 0x47D384-0x47D39A, inside that sort.

Changes from 1.7.2 (tagged "v1.7.3" in X3Perf.cpp):
- Hook 17 "ListSort" on 0x47D250, as a wrapper: the relevant nodes of the list are
  recorded before the game's sort and compared after it; the cache is marked dirty only
  if their order changed. The game's sort itself runs unchanged.
- A set of every node the last walk visited, to classify animation starts on uncached
  nodes (in the tree or not); the first 60 are followed up after the next walk
  (START-NOT-CACHED lines). 1.7.2 saw ~350 such starts per second near stations, which
  would force a full walk on about half of all frames.
- The writer trace stays on (WriterTrace=1) in case anything else reorders nodes.

Build: `build.bat` (writes SHA256SUMS.txt). On load: "X 3 Perf 1 point 7 point 3 ready".
Must stay 0: uncovered_frames, stack_mismatches, parent_mismatches.
