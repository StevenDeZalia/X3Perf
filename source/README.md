# X3Perf 1.19.2 (stage 3): local and member names

The third stage of the style pass (see STYLE_GUIDE.md). No behaviour change:
- Local variables, parameters and struct members in Google's snake_case: 49 in X3Perf.cpp
  (e.g. `cacheWouldAnswer` -> `cache_would_answer`, `curGen` -> `cur_gen`) and 5 in the injector.
  The list came from the compiler's own record of declarations in our files, so Windows and game
  structure fields (`dwSize`, `ContextFlags`, ...) keep their names.
- Reformatted with the same `.clang-format`; excluded regions unchanged.
- Runtime text says 1.19.2 (same length as before).

Checked before handing over: with comments removed, X3Perf.cpp and X3PerfInject.cpp equal 1.19.1
token for token after the renames (34,864 and 1,009 tokens); excluded regions unchanged; syntax
check clean.

Check on the laptop (no game test expected: no global variable was renamed):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.1 1.19.2
   Expected: .text IDENTICAL or "SAME INSTRUCTIONS ..., different order".
