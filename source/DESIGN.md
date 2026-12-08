# X3Perf 1.4 design: measuring faster rotation math (no game behaviour change)

Status: DESIGN (no code yet). Builds on 1.3.1 (all walk modes stay available).
Target: X3TC.exe 3.4 Steam, SHA-256 17584e39...26b4.

## 1. The function (from disassembly; HIGH on structure, MEDIUM on meaning)

`0x4F2240` is a quaternion slerp (spherical interpolation between two rotations)
on **16.16 fixed-point integers**. Custom calling convention:

| Input | Where | Meaning |
|---|---|---|
| EDI | pointer | quaternion A, 4 x int32 (value = int / 65536) |
| ECX | pointer | quaternion B, 4 x int32 |
| ESI | pointer | output, 4 x int32 |
| [esp+4] | int32, caller pops | t, 16.16 fixed point (0 = A, 65536 = B) |

Preserves EBX, ESI, EDI, EBP; clobbers EAX, ECX, EDX; leaves the x87 stack empty.

Algorithm, exactly as the machine code does it (x87, intermediates in registers):
1. Convert t, A, B to floating point (x 1/65536).
2. d = A . B (dot product).
3. Clamp and sign: if d > 1 -> d = 1; if d < -1 -> d = 1 and "negate" = true;
   else if d < 0 -> d = -d and "negate" = true.
4. theta = acos(d) (CRT acos at `0x52BC30`); s = sin(theta) (x87 `fsin`).
5. If s == 0: output = A unchanged, return.
6. w0 = sin((1 - t) * theta) / s; w1 = sin(t * theta) / s (two more `fsin`).
7. out[i] = trunc((w0 * A[i] + w1 * B[i]) * 65536), or `- w1 * B[i]` if "negate".
   Truncation via CRT `_ftol` at `0x52BB40` (already uses SSE2 `cvttsd2si` when the
   CRT detects SSE2).
(The early copies of A or B into the output for t < 0 / t > 1 are always
overwritten later, so they have no effect.)

Callers: 5 call sites, 4 of them in the animation pose code (`0x48DB40`-`0x48E4C0`),
so a single animated node can call it up to ~4 times per frame. 1.4 counts this.

Important detail: Direct3D 9 normally switches the game thread's x87 unit to
**single precision** (24-bit) unless the game opts out. The game's results are
therefore produced at whatever precision the game thread runs with. 1.4 runs
every reference measurement **on the game thread** so the conditions match, and
logs the x87 control word it finds.

Why it is slow: three `fsin` (each roughly 50-150 cycles, microcoded) plus a CRT
`acos`, plus 8 integer-to-float loads and 4 float-to-integer conversions.

## 2. Implementations measured

All compute the same algorithm (same branches, same truncation); they differ
only in how sin/acos/arithmetic are done. Output precision needed is 1/65536
(~1.5e-5) on values in [-1, 1], so single-precision floats (~6e-8) are enough.

| Name | Instruction set | How |
|---|---|---|
| `orig` | x87 (game) | the game's own function, called through the hook's trampoline |
| `port_x87` | x87 | C port of the algorithm using the CRT's sin/acos; checks that the port matches the game bit-for-bit (validates our reading of the code) |
| `sse2` | SSE2 | scalar float; polynomial sin on [0, pi/2] (Taylor to x^11, error < 1e-9) and acos (8-term Abramowitz-Stegun 4.4.46, error < 2e-8); no range reduction needed because theta is in [0, pi/2] after step 3; s = sqrt(1 - d^2) instead of sin(theta) |
| `sse41` | SSE4.1 | same math, 4 components at once; `dpps` for the dot product, `blendvps` for the sign |
| `avx_fma` | AVX + FMA | same math with fused multiply-add (results can differ slightly from `sse2`; that is measured) |

Each SIMD implementation lives in its own source file, compiled with only the
instruction set it is allowed to use. The rest of the DLL is built `/arch:IA32`
(plain x87), so nothing outside those files can require a newer CPU.

## 3. CPU and OS checks (at startup, logged)

`CPUID` leaf 1 and 7: SSE (EDX 25), SSE2 (EDX 26), SSE3 (ECX 0), SSE4.1 (ECX 19),
SSE4.2 (ECX 20), FMA (ECX 12), AVX (ECX 28), OSXSAVE (ECX 27), AVX2 (leaf 7 EBX 5),
AVX-512F (leaf 7 EBX 16). AVX/FMA additionally need `XGETBV(0) & 6 == 6`
(Windows saves the AVX registers). An implementation runs only if its check passes;
otherwise it is logged as skipped with the reason.

Also fixed in 1.4: the walker's `_mm_prefetch` (an SSE instruction) is now used
only when SSE is present. 1.0-1.3.1 were built with the compiler's default SSE2
setting and assume an SSE2 CPU; this is noted in CHANGES.md.

## 4. Test method: same conditions for every implementation

- **Sampling (game unchanged):** a hook at `0x4F2240` counts every call. On one
  "sample frame" every N seconds (default 10), it also records the inputs (A, B, t)
  and the game's own output of every call, up to 50,000 per sample.
  The game always uses its own result.
- **Benchmark round** (right after the sample frame, on the game thread, excluded
  from walk timing):
  - all available implementations run on the **same recorded inputs**, one after
    another, within well under a millisecond;
  - the order **rotates** every round (orig, port, sse2, sse41, avx; then port,
    sse2, ... orig) so no implementation always runs first or last;
  - one warm-up pass per round is discarded;
  - timed with the CPU timestamp counter, calibrated against QPC at startup.
- **Per implementation, per round:** ns per call; outputs equal to the game's;
  largest difference in 1/65536 units; count of differences > 1 unit.
- **`orig` re-run check:** the game's function, re-run on the recorded inputs,
  must reproduce the recorded outputs exactly. If not, the conditions differ
  (e.g. x87 precision changed) and that round is flagged.

## 5. Logs

`X3Perf-math.log`, one line per round:
`seconds, calls_per_frame, samples, impl, ns_per_call, exact_pct, max_diff_units, diffs_over_1, projected_ms_saved_per_frame`
plus a header with the CPU features found, the x87 control word, and each
implementation's available / skipped status.

`projected_ms_saved_per_frame = calls_per_frame * (ns_orig - ns_impl) / 1e6`.
`X3Perf.log` keeps the 1.3.1 walk columns.

## 6. Decision rules (for 1.5)

- An implementation is **acceptable** if max difference <= 1 unit (1/65536) and
  differences are rare (target < 0.1% of outputs), or if the plan owner accepts
  more after seeing where the differences occur.
- Keep **one** fast path (likely `sse2`) unless another saves > ~0.1 ms/frame on
  both test machines and is equally accurate.
- 1.5 adds `MathPath = Auto / x87 / SSE2 / SSE4.1 / AVX` and a hotkey with beeps,
  for in-game A/B (frame rate, walk time) using the same rapid-switching method as 1.3.

## 7. Hook details

- `0x4F2240` starts `83 EC 4C` (`sub esp,4Ch`) + `DB 44 24 50` (`fild [esp+50h]`):
  7 bytes moved to the trampoline, both stack-relative and position-independent.
  Signature check covers the first 16 bytes; nothing patched on mismatch.
- Hook stores A, B, t (values, not pointers) before calling the original, since
  the original clobbers ECX; re-pushes t, calls the trampoline, records the output.
- Not sampling: the hook only increments a counter and jumps to the trampoline.

## 8. Risks

| Risk | Handling |
|---|---|
| Wrong reading of the algorithm | `port_x87` must match `orig` exactly; any mismatch is logged |
| x87 precision differs between game and harness | everything runs on the game thread; control word logged; `orig` re-run check |
| SSE/AVX on an unsupported CPU | CPUID + XGETBV gating; x87-default build; per-file instruction sets |
| Benchmark hitch | < 1 ms every 10 s, excluded from timing; sample size configurable |
| Build mismatch | signature checks as in all previous versions |

## 9. Confidence
- Function structure and calling convention: HIGH (machine code).
- It is the animation pose interpolation: MEDIUM-HIGH (callers are the pose code
  reached from the walk's per-node work).
- Expected gain: LOW until measured. Rough guess: a few hundred ns per call now,
  tens of ns with SSE2; with ~1-4 calls per active node that could be 1-3 ms/frame
  on X01, which is why it is worth measuring.
