# X3Perf 1.19.7 (stage 7b): skip-pass state grouped

One change from 1.19.6: the collision skip pass's state, 30 separate globals named `g_sk_*`, is now
one struct, `g_sk` (`SkipState`, aligned to 64 bytes), with the fields SkipFrom reads on every call
first. Built like 1.19.6 (`/GL` + `/LTCG`).

Why: in the 1.19.6 A/B, battles were slower than 1.19.5 (collision pass +6%, frame +2.4% at 1,000
objects; standing still unchanged). Map files of both builds (`diag-ltcg\`) showed:
- SkipFrom's main loop is the same instructions in both builds;
- but the globals SkipFrom uses moved from 10 cache lines (grouped, in source order) to 25,
  each shared with unrelated data. More cache lines per call means more misses, which fits a
  slowdown that grows with the number of objects and does not show when standing still.
In one struct the fields stay together whatever order the compiler and linker choose, so the
layout no longer depends on LTCG (or, later, on how the files are compiled).

Runtime text says 1.19.7 (same length as before). No behaviour change: same fields, same initial
values (`hand_list` starts at 0xFFFFFFFF, everything else at 0).

Checked before handing over: syntax check clean (32-bit Windows target); clang-format changed only
the new struct.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.6 1.19.7
   Expected: instructions DIFFER (addresses of the skip state change). Then an A/B against 1.19.5,
   same procedure as for 1.19.6.
