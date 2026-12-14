# X3Perf 1.19.6 (stage 7a): link-time code generation

The first half of the last style-pass stage (separate compilation). Build change only; the source
is 1.19.5's apart from the version text:
- `X3Perf.cpp` is compiled with `/GL` and the DLL is linked with `/LTCG` (link-time code
  generation). This lets the optimiser inline across files once the code is split into separately
  compiled files in 1.19.7. Doing it on its own first shows what LTCG alone changes.
- The Slerp files are compiled as before (no `/GL`), so each keeps its own instruction set
  (IA32, SSE2, AVX2).
- The injector is unchanged.
- Runtime text says 1.19.6 (same length as before).

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.5 1.19.6
   - .text IDENTICAL or "SAME INSTRUCTIONS ..., different order": no game test needed.
   - "some global variables are at different addresses" or "instructions DIFFER": LTCG has
     changed the generated code, so a short calm + battle A/B against 1.19.5 decides whether it
     stays.
