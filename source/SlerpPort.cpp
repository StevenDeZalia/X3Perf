// X3Perf 1.4 - straight C port of the game's slerp at 0x4F2240 (x87, CRT sin/acos).
// Built /arch:IA32. Purpose: prove our reading of the machine code. Should match the
// game's outputs exactly or nearly so (differences can come from intermediate
// precision: the game keeps some values in 80-bit x87 registers).
#include "Slerp.h"
#include <math.h>

static void SlerpOne(const SlerpIn& in, int* out)
{
    const double s = 1.0 / 65536.0;
    double t = in.t * s;
    double a0 = in.a[0] * s, a1 = in.a[1] * s, a2 = in.a[2] * s, a3 = in.a[3] * s;
    double b0 = in.b[0] * s, b1 = in.b[1] * s, b2 = in.b[2] * s, b3 = in.b[3] * s;

    double d = a0 * b0 + a1 * b1 + a2 * b2 + a3 * b3;
    bool neg = false;
    if (d > 1.0)        { d = 1.0; }
    else if (d < -1.0)  { d = 1.0; neg = true; }
    else if (d < 0.0)   { d = -d;  neg = true; }

    double theta = acos(d);
    double sn = sin(theta);
    if (sn == 0.0) { out[0] = in.a[0]; out[1] = in.a[1]; out[2] = in.a[2]; out[3] = in.a[3]; return; }

    double inv = 1.0 / sn;
    double w0 = sin((1.0 - t) * theta) * inv;
    double w1 = sin(t * theta) * inv;
    if (neg) {
        out[0] = (int)((w0 * a0 - w1 * b0) * 65536.0);
        out[1] = (int)((w0 * a1 - w1 * b1) * 65536.0);
        out[2] = (int)((w0 * a2 - w1 * b2) * 65536.0);
        out[3] = (int)((w0 * a3 - w1 * b3) * 65536.0);
    } else {
        out[0] = (int)((b0 * w1 + w0 * a0) * 65536.0);
        out[1] = (int)((b1 * w1 + w0 * a1) * 65536.0);
        out[2] = (int)((b2 * w1 + w0 * a2) * 65536.0);
        out[3] = (int)((b3 * w1 + w0 * a3) * 65536.0);
    }
}

void SlerpBatch_PortX87(const SlerpIn* in, int (*out)[4], int n)
{
    for (int i = 0; i < n; i++) SlerpOne(in[i], out[i]);
}
