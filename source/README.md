# X3Perf 1.7: CACHE-COMPARE (game unchanged)

First stage of 1.7 (design: `DESIGN.md`). The game still runs the full walk
(REPLACEMENT, proven exact since 1.2). 1.7 checks, frame by frame, that a cached walk
would have done exactly the same work, using the new rules:
- attach / detach / destroy of a node only matter if the node is cached or an ancestor
  of a cached node ("relevant"); animation start only if the node is not cached;
  create / clone / keyframe event / object destroy always; stop animation never.
- if a hook fires while the walk runs, a cached walk would resume as a full walk right
  after the current node. 1.7 rebuilds that resume position from the node's parent chain
  and checks it against the real walker's position.
Slerp*, Slerp.h, X3PerfInject.cpp unchanged from 1.5. History: top of X3Perf.cpp.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.7` then `build.bat`
(also writes SHA256SUMS.txt).
On load you hear: "X 3 Perf 1 point 7 ready. Walk: Replacement. Math: Auto, A V X.
Cache compare on."

## What must stay 0
`uncovered_frames` (rules said "no change" but the list changed) and `stack_mismatches`
(resume position wrong). Details in X3Perf-cache.log.

## What we hope to see
`cache_usable_frames` close to `census_frames` (1.6.1 rebuilt on every frame); per hook,
"not relevant" calls (X3Perf-cache.log, every 60 s) should be most of the
detach / attach calls.

## Test plan
X01: home sector 10 min normal + 10 min SETA, dock / undock, a few gate jumps and back.
Then X10 briefly. If everything stays 0, a long run before CACHED (1.7.1) is written.

## New / changed log columns
`resume_frames`, `uncovered_frames` (replace 1.6.1's same_frame / unexplained),
`relevant_calls`, `not_relevant_calls`, `stack_checks`, `stack_mismatches`
(covered_frames / dirty_but_covered_frames from 1.6.1 are gone).
