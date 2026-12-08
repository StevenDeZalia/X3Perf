// X3Perf 1.5 - SSE2 slerp (double precision). Built /arch:SSE2.
// Called only when CPUID reports SSE2.
#include <emmintrin.h>

static inline double Dot2_SSE2(__m128d a, __m128d b)
{
    __m128d m = _mm_mul_pd(a, b);
    return _mm_cvtsd_f64(_mm_add_sd(m, _mm_unpackhi_pd(m, m)));
}

#define IMPL_NAME   SlerpBatch_SSE2
#define DOT2(a, b)  Dot2_SSE2(a, b)
#define FMADD2(a, b, c) _mm_add_pd(_mm_mul_pd(a, b), c)
#define IMPL_ONE    Slerp1_SSE2
#include "SlerpFast.inl"
