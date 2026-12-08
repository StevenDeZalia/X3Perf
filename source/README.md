# X3Perf 1.7.2: CACHE-COMPARE + writer trace (game unchanged)

1.7.1 showed the parent pointers are always right (0 mismatches over every active node,
every frame) and the resume logic is right, but UNCOVERED frames remain: whole subtrees
under the same parent swap order with no relevant hook call. So some game code relinks
scene nodes without using the hooked attach / detach functions.

1.7.2 finds that code. On an UNCOVERED frame it finds the two sibling subtrees that swapped
and sets CPU data breakpoints (debug registers, game thread only) on their next / prev
links. Every instruction that writes one of them is recorded (WRITE-HIT lines in
X3Perf-cache.log: address, stack words). The breakpoints are removed after 2 minutes or
200 hits and re-armed on the next UNCOVERED frame (at most 10 times per session).
Nothing else changes; WriterTrace=0 in the ini switches it off.

Build: `build.bat` (writes SHA256SUMS.txt). On load: "X 3 Perf 1 point 7 point 2 ready".
Test: the same route as before (home sector, docking). The more UNCOVERED frames, the more
WRITE-HIT lines; a few minutes after the first WATCH line is enough.
