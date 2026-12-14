// X3Perf 1.5 - fast slerp, shared by the SSE2 / AVX+FMA files (SSE4.1 dropped
// after 1.4: no gain). Same branches and truncation as the game's 0x4F2240.
// Differences are only in how sin/acos/arithmetic are computed. Double
// precision throughout: single-precision weights were tested offline and gave
// only ~82% exact outputs (max 3 units off), double gave ~99.95% exact (max 1
// unit) against an exact double-precision port.
//  - acos(d), d in [0,1]: Abramowitz & Stegun 4.4.46, |error| <= 2e-8
//  - sin(x), x in [0, pi/2]: Taylor series to x^11, both sines at once in a
//  vector
//  - sin(acos(d)) = sqrt(1 - d^2)
// t outside [0,1] (not expected) falls back to the CRT sin for that call.
//
// The including file defines IMPL_NAME, IMPL_ONE (v1.5), FMADD2(a,b,c) (__m128d
// a*b+c), and either USE_AVX (256-bit components) or DOT2(a,b) (double, dot of
// two __m128d lanes).

#include "Slerp.h"
#include <math.h>

static inline double AcosPoly(double x)  // 0 <= x < 1
{
  double p = -0.0012624911;
  p = p * x + 0.0066700901;
  p = p * x - 0.0170881256;
  p = p * x + 0.0308918810;
  p = p * x - 0.0501743046;
  p = p * x + 0.0889789874;
  p = p * x - 0.2145988016;
  p = p * x + 1.5707963050;
  return sqrt(1.0 - x) * p;
}

static inline __m128d Sin2(__m128d x)  // both lanes in [0, pi/2]
{
  __m128d x2 = _mm_mul_pd(x, x);
  __m128d p = _mm_set1_pd(-1.0 / 39916800.0);
  p = FMADD2(p, x2, _mm_set1_pd(1.0 / 362880.0));
  p = FMADD2(p, x2, _mm_set1_pd(-1.0 / 5040.0));
  p = FMADD2(p, x2, _mm_set1_pd(1.0 / 120.0));
  p = FMADD2(p, x2, _mm_set1_pd(-1.0 / 6.0));
  p = FMADD2(p, x2, _mm_set1_pd(1.0));
  return _mm_mul_pd(p, x);
}

// v1.5: works on pointers so the game's own buffers can be used directly
static inline void SlerpCore(const int* ia, const int* ib, int it, int* out) {
  const int a0 = ia[0], a1 = ia[1], a2 = ia[2],
            a3 = ia[3];  // copies, in case out aliases A
  const double sc = 1.0 / 65536.0;
#if defined(USE_AVX)
  __m256d A = _mm256_mul_pd(
      _mm256_cvtepi32_pd(_mm_loadu_si128(reinterpret_cast<const __m128i*>(ia))),
      _mm256_set1_pd(sc));
  __m256d B = _mm256_mul_pd(
      _mm256_cvtepi32_pd(_mm_loadu_si128(reinterpret_cast<const __m128i*>(ib))),
      _mm256_set1_pd(sc));
  __m256d m = _mm256_mul_pd(A, B);
  __m128d m2 =
      _mm_add_pd(_mm256_castpd256_pd128(m), _mm256_extractf128_pd(m, 1));
  double d = _mm_cvtsd_f64(_mm_add_sd(m2, _mm_unpackhi_pd(m2, m2)));
#else
  const __m128d S = _mm_set1_pd(sc);
  __m128d Alo = _mm_mul_pd(
      _mm_cvtepi32_pd(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(ia))),
      S);
  __m128d Ahi = _mm_mul_pd(_mm_cvtepi32_pd(_mm_loadl_epi64(
                               reinterpret_cast<const __m128i*>(ia + 2))),
                           S);
  __m128d Blo = _mm_mul_pd(
      _mm_cvtepi32_pd(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(ib))),
      S);
  __m128d Bhi = _mm_mul_pd(_mm_cvtepi32_pd(_mm_loadl_epi64(
                               reinterpret_cast<const __m128i*>(ib + 2))),
                           S);
  double d = DOT2(Alo, Blo) + DOT2(Ahi, Bhi);
#endif
  double t = it * sc;

  bool neg = false;
  if (d > 1.0) {
    d = 1.0;
  } else if (d < -1.0) {
    d = 1.0;
    neg = true;
  } else if (d < 0.0) {
    d = -d;
    neg = true;
  }
  if (d >= 1.0) {
    {
      out[0] = a0;
      out[1] = a1;
      out[2] = a2;
      out[3] = a3;
    }
    return;
  }  // theta = 0, sin = 0: the game returns A

  double theta = AcosPoly(d);
  double w0, w1;
  if (t < 0.0 || t > 1.0) {  // outside the polynomial's range: use the CRT
    double sn = sin(theta);
    if (sn == 0.0) {
      {
        out[0] = a0;
        out[1] = a1;
        out[2] = a2;
        out[3] = a3;
      }
      return;
    }
    double inv = 1.0 / sn;
    w0 = sin((1.0 - t) * theta) * inv;
    w1 = sin(t * theta) * inv;
  } else {
    double sn = sqrt(1.0 - d * d);
    if (sn < 1e-6) {  // tiny angle: sin(k*theta)/sin(theta) -> k
      w0 = 1.0 - t;
      w1 = t;
    } else {
      __m128d s = Sin2(_mm_set_pd(t * theta, (1.0 - t) * theta));
      double inv = 1.0 / sn;
      w0 = _mm_cvtsd_f64(s) * inv;
      w1 = _mm_cvtsd_f64(_mm_unpackhi_pd(s, s)) * inv;
    }
  }
  if (neg) w1 = -w1;

#if defined(USE_AVX)
  __m256d r = _mm256_fmadd_pd(B, _mm256_set1_pd(w1),
                              _mm256_mul_pd(A, _mm256_set1_pd(w0)));
  r = _mm256_mul_pd(r, _mm256_set1_pd(65536.0));
  _mm_storeu_si128(reinterpret_cast<__m128i*>(out),
                   _mm256_cvttpd_epi32(r));  // truncate, like the game
#else
  const __m128d W0 = _mm_set1_pd(w0), W1 = _mm_set1_pd(w1),
                K = _mm_set1_pd(65536.0);
  __m128d rlo = _mm_mul_pd(FMADD2(Blo, W1, _mm_mul_pd(Alo, W0)), K);
  __m128d rhi = _mm_mul_pd(FMADD2(Bhi, W1, _mm_mul_pd(Ahi, W0)), K);
  _mm_storeu_si128(
      reinterpret_cast<__m128i*>(out),
      _mm_unpacklo_epi64(_mm_cvttpd_epi32(rlo),
                         _mm_cvttpd_epi32(rhi)));  // truncate, like the game
#endif
}

void IMPL_NAME(const SlerpIn* in, int (*out)[4], int n) {
  for (int i = 0; i < n; i++) SlerpCore(in[i].a, in[i].b, in[i].t, out[i]);
}

void IMPL_ONE(const int* a, const int* b, int t, int* out)  // v1.5
{
  SlerpCore(a, b, t, out);
}
