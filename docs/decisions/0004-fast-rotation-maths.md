# 0004: Fast rotation maths with differences up to 1/65536

- **Status:** Accepted
- **Date:** 2026-12-08
- **Version:** 1.5

## Context

The x87 rotation interpolation (0x4F2240) runs ~12,300 times per frame.

## Options considered

- Bit-exact C port (Exact): -0.32 ms, 0 differences.
- SSE2 / AVX+FMA versions: ~8x faster per call in isolation; 0.051% of output values differ by
  exactly one unit (1/65536, the game's own fixed-point step); 0 differences larger than that in
  1.98 billion checked calls.
- A single-precision variant: rejected offline (only ~82% identical, up to 3 units).

## Decision

Auto picks AVX+FMA, then SSE2, then x87 by CPUID and XGETBV. Exact remains available if bit-exact
results are ever required.

## Consequences

- -12.8% walk time at normal speed, -16.5% under SETA.
- Visible behaviour unchanged (differences at the game's resolution limit).
