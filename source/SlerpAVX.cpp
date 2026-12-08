// X3Perf 1.5 - AVX + FMA slerp (double precision, 4 components in one 256-bit register).
// Built /arch:AVX2. Called only when CPUID reports AVX and FMA AND Windows saves the
// AVX registers (XGETBV).
#include <immintrin.h>

#define USE_AVX
#define IMPL_NAME   SlerpBatch_AVXFMA
#define FMADD2(a, b, c) _mm_fmadd_pd(a, b, c)                  // fused multiply-add
#define IMPL_ONE    Slerp1_AVXFMA
#include "SlerpFast.inl"
