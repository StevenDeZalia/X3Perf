# X3Perf 1.6.1: cached-list census, every-frame check

1.6's first run (X01, 81 s): 0 unexplained changes, but every frame was a rebuild,
because two functions run on every frame: ~10 detach/attach pairs (from 0x4294E0) and
~218 calls of 0x416310. 1.6.1 finds out whether those calls really change the list of
working nodes. Game behaviour is still unchanged (same as 1.5 / 1.6).

Changes from 1.6 (all tagged "v1.6.1" in X3Perf.cpp):
- The simulated cache is compared on every frame, also when a hook fired (pointer
  comparison only, node memory is not read). Each hook gets "false alarm" (list still
  covered) and "real change" counts in X3Perf-cache.log.
- New columns: `covered_frames` (frames where the previous list still covered this one:
  how often a cache could be used with perfect change detection) and
  `dirty_but_covered_frames`.
- 0x416310 (SetLinkDirect) is count-only: its link write happens right after calls to
  NodeCreateA and AttachToParent, which are hooked (Ghidra).
- The projection pass also runs on dirty frames unless a node-destroy hook fired.
Design: `..\1.6\DESIGN.md`. Build: `build.bat` here (writes SHA256SUMS.txt).

## Test
Same as 1.6: X01 10 min normal + 10 min SETA; X10 if time allows.
Listen for "X 3 Perf 1 point 6 point 1 ready ... Census on."
