# X3Perf 1.7.1: CACHE-COMPARE with exact ancestors (game unchanged)

1.7's first run (X01, ~75 s): 91% of frames would have used the cache and every resume
check was correct, but ~7 frames per minute were UNCOVERED: in one scene object, nodes
swapped places while only "not relevant" attach/detach calls had been seen. Likely cause:
the parent pointers (+0x18) used to find a cached node's ancestors miss some real
ancestors, so some nodes were wrongly treated as not relevant.

Changes from 1.7 (tagged "v1.7.1" in X3Perf.cpp):
- The relevant set is built from the walker's own stack (the exact ancestors the walk
  goes through), every full walk, and swapped in when the cache is rebuilt.
- Every active node's +0x18 is compared with its parent in the walk:
  `parent_mismatches` column and PARENT-MISMATCH lines in X3Perf-cache.log.
- The resume check is sampled at every 1000th active node every 50 frames (was 1 node).
- UNCOVERED lines now also list the neighbouring nodes in both lists.
Design: `..\1.7\DESIGN.md`. Build: `build.bat` (writes SHA256SUMS.txt).

## Test
Same as 1.7. Listen for "X 3 Perf 1 point 7 point 1 ready ... Cache compare on."
Must stay 0: uncovered_frames, stack_mismatches. parent_mismatches tells us whether the
parent pointers can be trusted for the resume logic.
