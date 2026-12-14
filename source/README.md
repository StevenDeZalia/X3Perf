# X3Perf 1.19.4 (stage 5): one file per component

The fifth stage of the style pass (see STYLE_GUIDE.md). No behaviour change:
- The 5,800-line X3Perf.cpp split into 21 component files in `src\` (walk, key hints, cached walk,
  rotation maths, change hooks, collision, shots, controller, driver, install, ...). Each starts
  with a short note on what it holds. X3Perf.cpp keeps the header (how to read the code, file map)
  and includes the files in their original order.
- Still one compilation unit: code order and linkage are unchanged, so the compiled code should be
  as in 1.19.3. The files use the `.inc` extension, Google's convention for files meant for
  textual inclusion. Separate compilation with headers is a later, riskier step.
- The header comment is protected from clang-format (1.19.1-1.19.3 had it re-wrapped into
  broken lines; rewritten here).
- build.bat also hashes `src\*.inc` into SHA256SUMS.txt.
- Runtime text says 1.19.4 (same length as before).

Checked before handing over: with the includes expanded and comments removed, the source equals
1.19.3 token for token (34,909 tokens); syntax check clean.

Check on the laptop:
1. Run build.bat in this folder (the src folder must be next to X3Perf.cpp).
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.3 1.19.4
   Expected: .text IDENTICAL, or "SAME INSTRUCTIONS ..., different order".
