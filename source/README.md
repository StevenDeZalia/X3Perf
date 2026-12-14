# X3Perf 1.19 (stage 1): comments only

The first stage of the style pass (see STYLE_GUIDE.md). No behaviour change:
- New file header with a "how to read this file" note and a section map; the 584-line version
  history moved out (it is in CHANGELOG.md and in the sealed 1.18.3 folder).
- A comment on every function that lacked one (about 70), and a HOOK CONTRACT block on each
  assembly hook: entry address, registers in and out, what is preserved, where it returns,
  which signature check protects it.
- Notes on the collision flag masks (0x8200404 / 0x20000).
- 178 comments that were only a version tag ("// v1.17") removed.
- The inline-assembly variable `out` renamed `result` (clears warning C4405; same code).

Runtime text (log headers, the spoken "ready" line) still says 1.18.3 on purpose, so the compiled
code can be shown to be identical.

Check (no game test needed):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  compare.bat 1.18.3 1.19
   Expected: ".text IDENTICAL" for X3Perf.dll and X3PerfInject.exe. A few differing bytes in
   .rdata are expected (build time stamps).
