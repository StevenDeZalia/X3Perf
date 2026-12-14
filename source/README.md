# X3Perf 1.19.5 (stage 6): C++ casts

The sixth stage of the style pass (see STYLE_GUIDE.md). No behaviour change:
- Every C-style cast replaced: 280 in X3Perf.cpp and `src\*.inc`, 5 in X3PerfInject.cpp,
  8 in SlerpPort.cpp, 6 in SlerpFast.inl.
  - `static_cast` for number conversions and `void*` to typed pointers (calloc, VirtualAllocEx).
  - `reinterpret_cast` for game addresses to pointers (`reinterpret_cast<volatile DWORD*>(y)`),
    function addresses to DWORD, and pointer-type changes (`const __m128i*` in the SIMD loads).
  - The kind for each cast came from clang-tidy (google-readability-casting); where it could not
    decide, reinterpret_cast was used. A wrong choice (for example one that drops const) does not
    compile, so the syntax check catches it.
- Runtime text says 1.19.5 (same length as before).

Checked before handing over:
- clang-tidy now reports 0 C-style casts (32-bit Windows target).
- Syntax check clean, including the three `__try` blocks.
- clang-format changed only whitespace; no lines over 80 characters were added.

Check on the laptop:
1. Run build.bat in this folder (the src folder must be next to X3Perf.cpp).
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.4 1.19.5
   Expected: .text IDENTICAL, or "SAME INSTRUCTIONS ..., different order".
