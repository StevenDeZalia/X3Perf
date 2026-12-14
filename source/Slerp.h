// X3Perf 1.5 - shared declarations for the rotation-math (quaternion slerp)
// implementations. Every implementation computes the same algorithm as the
// game's 0x4F2240 (see DESIGN.md), on 16.16 fixed-point inputs, and
// writes 16.16 fixed-point outputs (truncated).
#pragma once

struct SlerpIn {
  int a[4];  // quaternion A, value * 65536
  int b[4];  // quaternion B, value * 65536
  int t;     // interpolation factor, value * 65536
};

// Batch entry point: out[i] = slerp(in[i]) for i in [0, n)
typedef void (*SlerpBatchFn)(const SlerpIn* in, int (*out)[4], int n);

// SlerpPort.cpp  (built /arch:IA32, plain x87): straight C port using the CRT's
// sin/acos
void SlerpBatch_PortX87(const SlerpIn* in, int (*out)[4], int n);
// SlerpSSE2.cpp  (built /arch:SSE2): call only if the CPU has SSE2
void SlerpBatch_SSE2(const SlerpIn* in, int (*out)[4], int n);
// SlerpAVX.cpp   (built /arch:AVX2, uses FMA): call only if AVX + FMA + OS
// support are present
void SlerpBatch_AVXFMA(const SlerpIn* in, int (*out)[4], int n);

// v1.5: single-call versions used in the game (same math as the batch
// versions). out may alias a or b: inputs are fully read before anything is
// written.
void Slerp1_PortX87(const int* a, const int* b, int t, int* out);  // "Exact"
void Slerp1_SSE2(const int* a, const int* b, int t, int* out);
void Slerp1_AVXFMA(const int* a, const int* b, int t, int* out);
