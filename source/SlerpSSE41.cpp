// X3Perf 1.4 - SSE4.1 slerp (double precision). Built /arch:SSE2 plus SSE4.1 intrinsics.
// Called only when CPUID reports SSE4.1 (and SSE2).
#include <smmintrin.h>

#define IMPL_NAME   SlerpBatch_SSE41
#define DOT2(a, b)  _mm_cvtsd_f64(_mm_dp_pd(a, b, 0x31))   // SSE4.1 dot product
#define FMADD2(a, b, c) _mm_add_pd(_mm_mul_pd(a, b), c)
#include "SlerpFast.inl"
