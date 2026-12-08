// X3Perf.dll - hooks for X3: Terran Conflict 3.4 (Steam build)
// Version 1.4: 1.3.1 plus a rotation-math lab: counts and samples the game's quaternion
// slerp (0x4F2240) and benchmarks x87 / SSE2 / SSE4.1 / AVX+FMA versions on the same
// recorded inputs, without changing the game's results. Design: DESIGN.md (this folder).
//
// VERSION HISTORY
//   1.0  2026-12-07  Per-frame timing of the universe walk; visit/linked/flagged
//                    counters per frame. Frozen copy: C:\X3Logs\X3Perf\X3Perf.cpp
//   1.1  2026-12-07  Census every N seconds (link stability, idle nodes, classes).
//                    Frozen copy: C:\X3Logs\X3Perf\1.1\X3Perf.cpp
//   1.2  2026-12-07  New: iterative walker that follows the same pointers in the
//                    same order, skips idle nodes and runs the game's own per-node
//                    code for active ones; COMPARE mode; mode hotkey.
//                    Census (1.1) is not carried over: use 1.1 for census runs.
//                    Lines new in 1.2 are tagged "v1.2"; timing/patching code
//                    is unchanged from 1.0/1.1 unless tagged.
//                    Frozen copy: C:\X3Logs\X3Perf\1.2\X3Perf.cpp
//   1.3  2026-12-07  1.2 passed COMPARE (146,084 frames, 0 mismatches: X01 and
//                    X10, normal speed and SETA, menu). REPLACEMENT unlocked in
//                    the ini; new hotkey Ctrl+Shift+F10 toggles ORIGINAL <->
//                    REPLACEMENT directly for clean A/B; starts in ORIGINAL.
//                    Walker and per-node logic identical to 1.2. Tagged "v1.3".
//                    Result: REPLACEMENT correct but no faster (5.446 vs 5.438 ms
//                    per frame on X01). Frozen copy: C:\X3Logs\X3Perf\1.3\X3Perf.cpp
//   1.3.1 2026-12-07 Measurement: in REPLACEMENT, times the game's per-node work
//                    (CallSelf) separately, so walk = traversal + per-node work.
//                    Sound cue and window-title label on every mode switch.
//                    Walker logic unchanged. Tagged "v1.3.1".
//                    Frozen copy: C:\X3Logs\X3Perf\1.3.1\X3Perf.cpp
//                    Note: 1.0-1.3.1 were built with MSVC's default /arch:SSE2 and use
//                    an SSE prefetch, so they assume an SSE2 CPU.
//   1.4  2026-12-08  Rotation-math lab (measurement only; the game keeps its own
//                    results): hook on 0x4F2240 counts calls per frame; every N s one
//                    frame's calls (inputs + game outputs) are recorded and every
//                    available implementation is timed on the same inputs, on the game
//                    thread, in rotating order. CPU/OS feature checks (CPUID, XGETBV);
//                    this file is built /arch:IA32 and SSE/AVX code lives only in the
//                    Slerp*.cpp files, called only when supported. Walker prefetch now
//                    used only if the CPU has SSE. Tagged "v1.4".
//
// Target: X3TC.exe SHA-256 17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4
//
//   0x0048FDF0  walk driver, called once per frame from the main loop (0x404AEE)
//   0x0048FB50  recursive per-node visit (__thiscall, ECX = node), post-order
//   0x0048FB84  first instruction after the child loop (the per-node work)
//   0x00604708  number of nodes the walk collected this frame (max 1024)
//
// Node fields (MEDIUM): +0x00 next sibling, +0x0C child list (sentinel-terminated),
// +0x1F4 flags, +0x258 link id. A node is "active" if (link != 0 and flag 0x200
// clear) or flag 0x1000 set; otherwise the original code does nothing for it.
//
// Safety: signature check on every byte the hooks and the self-only thunk rely
// on; nothing is patched on any mismatch. REPLACEMENT is off unless
// AllowReplacement=1. Build as 32-bit (x86) only. See README.md.

#if !defined(_M_IX86)
#error X3Perf must be built as 32-bit x86 (use the "x86 Native Tools Command Prompt").
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <share.h>
#include <string.h>
#include <xmmintrin.h>   // v1.2: _mm_prefetch
#include <vector>        // v1.2: COMPARE sequences
#include <intrin.h>      // v1.3.1: __rdtsc
#include <immintrin.h>   // v1.4: _xgetbv (instruction only; no SSE code is generated in this file)
#include "Slerp.h"       // v1.4
#pragma comment(lib, "user32.lib")   // v1.2 build fix: GetAsyncKeyState (hotkey)
// v1.2: C4733 warns that VisitSelf writes FS:[0]. That is intended: it rebuilds the
// game's own SEH frame, and the handler (0x5304D0) lives in X3TC.exe, which is what
// Windows checks it against, not this DLL.
#pragma warning(disable: 4733)

// ---------------------------------------------------------------------------
// Target addresses and expected bytes (X3TC.exe 3.4, fixed base 0x400000)
// ---------------------------------------------------------------------------
static const DWORD ADDR_DRIVER    = 0x0048FDF0;
static const DWORD ADDR_VISIT     = 0x0048FB50;
static const DWORD ADDR_SELFWORK  = 0x0048FB84;   // v1.2
static const DWORD ADDR_COLLECTED = 0x00604708;

static const BYTE SIG_DRIVER[] = { 0xA1,0x4C,0x46,0x60,0x00, 0x53, 0x56, 0x8B,0x70,0x28,
                                   0x33,0xDB, 0x39,0x1E, 0x57, 0x89 };
// v1.2: extended to cover the whole prologue, the child loop and the first
// instruction of the per-node work, because the self-only thunk depends on them.
static const BYTE SIG_VISIT[]  = {
    0x6A,0xFF,                                  // push -1
    0x64,0xA1,0x00,0x00,0x00,0x00,              // mov eax,fs:[0]
    0x68,0xD0,0x04,0x53,0x00,                   // push 0x5304D0 (SEH handler)
    0x50,                                       // push eax
    0x64,0x89,0x25,0x00,0x00,0x00,0x00,         // mov fs:[0],esp
    0x83,0xEC,0x20,                             // sub esp,20h
    0x53, 0x55, 0x56,                           // push ebx / ebp / esi
    0x8B,0xE9,                                  // mov ebp,ecx
    0x8B,0x75,0x0C,                             // mov esi,[ebp+0Ch]
    0x83,0x3E,0x00,                             // cmp dword [esi],0
    0x57,                                       // push edi
    0x74,0x0E,                                  // je 0x48FB84
    0x8B,0xCE,                                  // mov ecx,esi
    0xE8,0xD3,0xFF,0xFF,0xFF,                   // call 0x48FB50
    0x8B,0x36,                                  // mov esi,[esi]
    0x83,0x3E,0x00,                             // cmp dword [esi],0
    0x75,0xF2,                                  // jne 0x48FB76
    0x8B,0x8D,0x58,0x02,0x00,0x00 };            // 0x48FB84: mov ecx,[ebp+258h]
static const int STEAL_DRIVER = 5;
static const int STEAL_VISIT  = 8;

// v1.2: modes
enum { MODE_ORIGINAL = 0, MODE_COMPARE = 1, MODE_REPLACEMENT = 2 };
static const char* MODE_NAMES[] = { "ORIGINAL", "COMPARE", "REPLACEMENT" };

// ---------------------------------------------------------------------------
// State (game main thread only, except during installation)
// ---------------------------------------------------------------------------
static HMODULE g_self;
static FILE*   g_log;
static FILE*   g_cmpLog;                 // v1.2
static int     g_mode = MODE_ORIGINAL;   // v1.2: requested mode
static int     g_frameMode;              // v1.2: mode used for the current frame
static int     g_allowReplacement;       // v1.2
static int     g_maxMismatchDetails = 50;// v1.2

static DWORD g_trampDriver;
static DWORD g_trampVisit;
static bool  g_hasSSE;                    // v1.4: set by DetectCpu() before any hook runs

static volatile LONG g_inWalk;           // v1.2: 1 while a top-level visit is running
static volatile LONG g_recording;        // v1.2: COMPARE: record nested visits
static volatile LONG g_visits;
static LONG  g_active;                   // v1.2
static unsigned __int64 g_selfTicks;     // v1.3.1: TSC ticks spent in per-node work this frame
static double g_tscPerMs;                // v1.3.1: TSC calibration
static unsigned __int64 g_selfTicksSum;  // v1.3.1: per-second accumulator
static HWND  g_gameWnd;                  // v1.3.1
static char  g_baseTitle[256];           // v1.3.1

// v1.2: COMPARE state
static std::vector<DWORD> g_dry, g_live;
static LONG  g_dryVisits, g_liveVisits;
static bool  g_dryAborted;
static DWORD g_frameNo;

// per-second accumulators
static LARGE_INTEGER g_qpf;
static ULONGLONG g_startTick, g_windowStart;
static DWORD  g_frames;
static double g_msSum, g_msMax;
static ULONGLONG g_visitsSum, g_activeSum;
static DWORD  g_cmpFrames, g_cmpMismatchFrames, g_cmpSkipped, g_fallbacks, g_mismatchDetails;
static bool   g_hotkeyDown;

static void Log(FILE* f, const char* fmt, ...)
{
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fflush(f);
}

// ---------------------------------------------------------------------------
// v1.2: calling into the game
// ---------------------------------------------------------------------------
#define RD(a) (*(volatile DWORD*)(a))

static inline bool IsActive(DWORD n)
{
    DWORD flags = RD(n + 0x1F4);
    return (RD(n + 0x258) != 0 && !(flags & 0x200)) || (flags & 0x1000);
}

// Self-only entry: the original prologue of 0x48FB50, byte-for-byte in effect,
// then a jump past the child loop to 0x48FB84. The original epilogue returns to
// our caller. ECX = node.
__declspec(naked) static void VisitSelf(void)
{
    __asm {
        push 0xFFFFFFFF
        mov  eax, dword ptr fs:[0]
        push 0x005304D0
        push eax
        mov  dword ptr fs:[0], esp
        sub  esp, 0x20
        push ebx
        push ebp
        push esi
        mov  ebp, ecx
        mov  esi, [ebp + 0x0C]
        push edi
        push 0x0048FB84
        ret
    }
}

__declspec(noinline) static void CallSelf(DWORD node)
{
    __asm {
        mov  ecx, node
        call VisitSelf
    }
}

__declspec(noinline) static void CallOriginal(DWORD node)
{
    __asm {
        mov  ecx, node
        call dword ptr [g_trampVisit]
    }
}

// ---------------------------------------------------------------------------
// v1.2: iterative walker, equivalent to the original recursion:
//   c = [n+0C]; while [c] != 0 { visit(c); c = [c] (read after visit) }; self(n)
// dry = true: no calls, record active nodes in pre-order (for COMPARE).
// ---------------------------------------------------------------------------
#define MAX_DEPTH 4096
struct Frame { DWORD node; DWORD child; };
static Frame g_stack[MAX_DEPTH];

static inline void Prefetch3(DWORD n)
{
    if (!n) return;
    _mm_prefetch((const char*)n, _MM_HINT_T0);
    _mm_prefetch((const char*)(n + 0x1F4), _MM_HINT_T0);
    _mm_prefetch((const char*)(n + 0x258), _MM_HINT_T0);
}

static void Walk(DWORD root, bool dry)
{
    int sp = 0;
    g_stack[0].node = root;
    g_stack[0].child = RD(root + 0x0C);
    sp = 1;
    if (dry) { g_dryVisits++; if (IsActive(root)) g_dry.push_back(root); }
    else g_visits++;

    while (sp > 0) {
        Frame* f = &g_stack[sp - 1];
        DWORD c = f->child;
        DWORD cnext = c ? RD(c) : 0;
        if (cnext != 0) {                         // c is a real child (not the sentinel)
            if (sp >= MAX_DEPTH) {                // too deep: hand this subtree to the original code
                if (dry) { g_dryAborted = true; return; }
                g_fallbacks++;
                CallOriginal(c);                  // g_inWalk is set, so nested visits go straight to the original
                f->child = RD(c);
                continue;
            }
            if (g_hasSSE) Prefetch3(cnext);       // v1.4: prefetch is an SSE instruction: only if supported
            g_stack[sp].node = c;
            g_stack[sp].child = RD(c + 0x0C);
            sp++;
            if (dry) { g_dryVisits++; if (IsActive(c)) g_dry.push_back(c); }
            else g_visits++;
        } else {                                  // all children done: this node's own work
            DWORD n = f->node;
            if (!dry && IsActive(n)) {
                g_active++;
                unsigned __int64 t0 = __rdtsc();      // v1.3.1: time the game's per-node work
                CallSelf(n);
                g_selfTicks += __rdtsc() - t0;
            }
            sp--;
            if (sp > 0) {
                Frame* p = &g_stack[sp - 1];
                p->child = RD(p->child);          // next sibling, read after the subtree finished
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
// v1.2: records a nested visit of the original walk (COMPARE), pre-order, at entry
static void __cdecl RecordNested(DWORD node)
{
    g_liveVisits++;
    if (IsActive(node)) g_live.push_back(node);
}

// v1.2: every top-level call from the driver lands here
static void __cdecl TopLevelVisit(DWORD node)
{
    int mode = g_frameMode;
    g_inWalk = 1;
    if (mode == MODE_REPLACEMENT) {
        Walk(node, false);
        g_inWalk = 0;
        return;
    }
    if (mode == MODE_COMPARE) {
        g_dry.clear(); g_live.clear();
        g_dryVisits = g_liveVisits = 0; g_dryAborted = false;
        Walk(node, true);
        g_recording = 1;
        RecordNested(node);                       // the top-level node itself
    }
    g_visits++;                                   // the top-level node (nested ones are counted in Hook_Visit)
    CallOriginal(node);                           // the game's own walk, unchanged
    g_recording = 0;
    g_inWalk = 0;

    if (mode == MODE_COMPARE) {
        if (g_dryAborted) { g_cmpSkipped++; return; }
        bool same = g_dryVisits == g_liveVisits && g_dry.size() == g_live.size();
        size_t firstDiff = (size_t)-1;
        if (same) {
            for (size_t i = 0; i < g_dry.size(); i++)
                if (g_dry[i] != g_live[i]) { same = false; firstDiff = i; break; }
        }
        if (!same) {
            g_cmpMismatchFrames++;
            if (g_mismatchDetails < (DWORD)g_maxMismatchDetails) {
                g_mismatchDetails++;
                Log(g_cmpLog, "frame %lu root %08lX: visits new=%ld orig=%ld, active new=%u orig=%u, first difference at #%d (new %08lX, orig %08lX)\n",
                    g_frameNo, node, g_dryVisits, g_liveVisits, (unsigned)g_dry.size(), (unsigned)g_live.size(),
                    (int)firstDiff,
                    firstDiff != (size_t)-1 ? g_dry[firstDiff] : 0,
                    firstDiff != (size_t)-1 ? g_live[firstDiff] : 0);
            }
        }
        g_active += (LONG)g_live.size();
    }
}

__declspec(naked) static void Hook_Visit(void)
{
    __asm {
        cmp  dword ptr [g_inWalk], 0              ; v1.2: top-level call from the driver?
        jne  nested
        push ecx
        call TopLevelVisit
        add  esp, 4
        ret
    nested:                                       ; recursion inside the original walk
        add  dword ptr [g_visits], 1
        cmp  dword ptr [g_recording], 0
        je   go_on
        pushfd
        pushad
        push ecx
        call RecordNested
        add  esp, 4
        popad
        popfd
    go_on:
        jmp  dword ptr [g_trampVisit]
    }
}


// ===========================================================================
// v1.4: rotation-math lab
// ===========================================================================
static const DWORD ADDR_SLERP = 0x004F2240;
// sub esp,4Ch / fild [esp+50h] / push ebx / fld [0x564AF0] / fmul st(1),st
static const BYTE  SIG_SLERP[] = { 0x83,0xEC,0x4C, 0xDB,0x44,0x24,0x50, 0x53,
                                   0xD9,0x05,0xF0,0x4A,0x56,0x00, 0xDC,0xC9 };
static const int   STEAL_SLERP = 7;          // sub esp,4Ch + fild [esp+50h] (stack-relative)

static DWORD g_trampSlerp;
static volatile LONG g_slerpCalls;           // calls since the last driver call
static volatile LONG g_sampling;             // 1 during a sample frame
static SlerpIn  g_curIn;
static SlerpIn* g_samples;
static int    (*g_sampleOut)[4];
static int    (*g_scratch)[4];
static int    g_nSamples;
static int    g_mathLab = 1, g_maxSamples = 50000, g_benchSamples = 4000, g_sampleEvery = 10;
static FILE*  g_mathLog;
static ULONGLONG g_lastSampleTick, g_slerpCallsSum;
static DWORD  g_slerpFrames, g_round;
static bool   g_hasSSE2, g_hasSSE3, g_hasSSE41, g_hasSSE42, g_hasAVX, g_hasFMA, g_hasAVX2, g_hasAVX512F, g_osAVX;

static void DetectCpu(void)
{
    int r[4];
    __cpuid(r, 0);
    int maxLeaf = r[0];
    __cpuid(r, 1);
    g_hasSSE   = ((r[3] >> 25) & 1) != 0;
    g_hasSSE2  = ((r[3] >> 26) & 1) != 0;
    g_hasSSE3  = ( r[2]        & 1) != 0;
    g_hasFMA   = ((r[2] >> 12) & 1) != 0;
    g_hasSSE41 = ((r[2] >> 19) & 1) != 0;
    g_hasSSE42 = ((r[2] >> 20) & 1) != 0;
    bool osxsave = ((r[2] >> 27) & 1) != 0;
    g_hasAVX   = ((r[2] >> 28) & 1) != 0;
    if (maxLeaf >= 7) {
        __cpuidex(r, 7, 0);
        g_hasAVX2    = ((r[1] >> 5) & 1) != 0;
        g_hasAVX512F = ((r[1] >> 16) & 1) != 0;
    }
    g_osAVX = osxsave && ((_xgetbv(0) & 6) == 6);   // Windows saves the AVX registers
}

static void __cdecl SampleBefore(const int* a, const int* b, int t)
{
    memcpy(g_curIn.a, a, 16); memcpy(g_curIn.b, b, 16); g_curIn.t = t;
}
static void __cdecl SampleAfter(const int* out)
{
    if (g_nSamples < g_maxSamples) {
        g_samples[g_nSamples] = g_curIn;
        memcpy(g_sampleOut[g_nSamples], out, 16);
        g_nSamples++;
    }
}

// Entry: [esp]=return, [esp+4]=t, EDI=A, ECX=B, ESI=out. Not sampling: count and go.
__declspec(naked) static void Hook_Slerp(void)
{
    __asm {
        add  dword ptr [g_slerpCalls], 1
        cmp  dword ptr [g_sampling], 0
        jne  sample
        jmp  dword ptr [g_trampSlerp]
    sample:
        pushfd
        pushad
        mov  eax, [esp + 40]                  ; t (36 bytes pushed + return address)
        push eax
        push ecx                              ; B
        push edi                              ; A
        call SampleBefore
        add  esp, 12
        popad
        popfd
        push dword ptr [esp + 4]              ; t again, for the original
        call dword ptr [g_trampSlerp]         ; the game's own function, unchanged
        add  esp, 4
        pushfd
        pushad
        push esi                              ; out
        call SampleAfter
        add  esp, 4
        popad
        popfd
        ret
    }
}

__declspec(noinline) static void CallOrigSlerp(const int* a, const int* b, int* out, int t)
{
    __asm {
        push esi
        push edi
        push ebx
        mov  edi, a
        mov  ecx, b
        mov  esi, out
        push t
        call dword ptr [g_trampSlerp]
        add  esp, 4
        pop  ebx
        pop  edi
        pop  esi
    }
}
static void SlerpBatch_Orig(const SlerpIn* in, int (*out)[4], int n)
{
    for (int i = 0; i < n; i++) CallOrigSlerp(in[i].a, in[i].b, out[i], in[i].t);
}

struct MathImpl { const char* name; SlerpBatchFn fn; bool avail; const char* why; };
static MathImpl g_impls[5];
static const int NUM_IMPLS = 5;

static void InitImpls(void)
{
    MathImpl list[NUM_IMPLS] = {
        { "orig_x87", SlerpBatch_Orig,    true, "" },
        { "port_x87", SlerpBatch_PortX87, true, "" },
        { "sse2",     SlerpBatch_SSE2,    g_hasSSE2, "CPU has no SSE2" },
        { "sse41",    SlerpBatch_SSE41,   g_hasSSE2 && g_hasSSE41, "CPU has no SSE4.1" },
        { "avx_fma",  SlerpBatch_AVXFMA,  g_hasAVX && g_hasAVX2 && g_hasFMA && g_osAVX,
                      !g_osAVX ? "AVX not enabled by Windows/CPU" : "CPU lacks AVX2 or FMA" },
    };
    for (int i = 0; i < NUM_IMPLS; i++) g_impls[i] = list[i];
}

static void RunBench(ULONGLONG now)
{
    double secs = (now - g_startTick) / 1000.0;
    double callsPerFrame = g_slerpFrames ? (double)g_slerpCallsSum / g_slerpFrames : 0;
    int n = g_nSamples < g_benchSamples ? g_nSamples : g_benchSamples;
    if (n < 16) {
        Log(g_mathLog, "# %.1f s: only %d calls recorded in the sample frame, round skipped\n", secs, g_nSamples);
        g_slerpCallsSum = 0; g_slerpFrames = 0;
        return;
    }
    struct Res { bool ran; double ns; double exactPct; int maxDiff; int over1; } res[NUM_IMPLS];
    int warm = n < 256 ? n : 256;
    for (int i = 0; i < NUM_IMPLS; i++) {
        res[i].ran = false;
        if (g_impls[i].avail) g_impls[i].fn(g_samples, g_scratch, warm);   // warm-up, discarded
    }
    for (int j = 0; j < NUM_IMPLS; j++) {
        int idx = (j + (int)g_round) % NUM_IMPLS;                         // rotating order
        MathImpl& m = g_impls[idx];
        if (!m.avail) continue;
        unsigned __int64 c0 = __rdtsc();
        m.fn(g_samples, g_scratch, n);
        unsigned __int64 c1 = __rdtsc();
        long exact = 0; int maxDiff = 0, over1 = 0;
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 4; k++) {
                __int64 d = (__int64)g_scratch[i][k] - (__int64)g_sampleOut[i][k];
                if (d < 0) d = -d;
                if (d == 0) exact++;
                if (d > 1) over1++;
                if (d > maxDiff) maxDiff = (int)(d > 0x7FFFFFFF ? 0x7FFFFFFF : d);
            }
        res[idx].ran = true;
        res[idx].ns = g_tscPerMs > 0 ? (double)(c1 - c0) / g_tscPerMs * 1e6 / n : 0;
        res[idx].exactPct = 100.0 * exact / (4.0 * n);
        res[idx].maxDiff = maxDiff;
        res[idx].over1 = over1;
    }
    g_round++;
    double nsOrig = res[0].ns;
    for (int i = 0; i < NUM_IMPLS; i++) {
        if (!res[i].ran) continue;
        Log(g_mathLog, "%.1f,%u,%.0f,%d,%s,%.1f,%.3f,%d,%d,%.3f\n",
            secs, g_round, callsPerFrame, n, g_impls[i].name, res[i].ns, res[i].exactPct,
            res[i].maxDiff, res[i].over1, callsPerFrame * (nsOrig - res[i].ns) / 1e6);
    }
    g_slerpCallsSum = 0; g_slerpFrames = 0;
}

// Called at the start of every driver call (once per frame). Returns true if this
// frame is a sample frame (its walk timing is then left out).
static bool MathLabFrame(ULONGLONG now)
{
    if (!g_mathLab || !g_trampSlerp) return false;
    static bool cwLogged = false;
    if (!cwLogged) {
        cwLogged = true;
        WORD cw;
        __asm fnstcw cw
        int pc = (cw >> 8) & 3;
        Log(g_mathLog, "# x87 control word on the game thread: 0x%04X (precision: %s)\n", cw,
            pc == 0 ? "24-bit single" : pc == 2 ? "53-bit double" : pc == 3 ? "64-bit extended" : "reserved");
        Log(g_mathLog, "seconds,round,calls_per_frame,samples,impl,ns_per_call,exact_pct,max_diff_units,diffs_over_1,projected_ms_saved_per_frame\n");
    }
    g_slerpCallsSum += g_slerpCalls; g_slerpFrames++; g_slerpCalls = 0;
    if (g_sampling) {                         // the sample frame just finished
        g_sampling = 0;
        RunBench(now);
        return false;
    }
    if (now - g_lastSampleTick >= (ULONGLONG)g_sampleEvery * 1000) {
        g_lastSampleTick = now;
        g_nSamples = 0;
        g_sampling = 1;
        return true;
    }
    return false;
}

typedef void (__cdecl *DriverFn)(void);

static void FlushWindow(ULONGLONG now)
{
    if (g_frames == 0) { g_windowStart = now; return; }
    double secs = (now - g_startTick) / 1000.0;
    double selfMs = g_tscPerMs > 0 ? (double)g_selfTicksSum / g_tscPerMs / g_frames : 0;   // v1.3.1
    Log(g_log, "%.1f,%s,%lu,%.3f,%.3f,%.0f,%.0f,%lu,%lu,%lu,%lu,%.3f,%.3f\n",
        secs, MODE_NAMES[g_frameMode], g_frames, g_msSum / g_frames, g_msMax,
        (double)g_visitsSum / g_frames, (double)g_activeSum / g_frames,
        g_cmpFrames, g_cmpMismatchFrames, g_cmpSkipped, g_fallbacks,
        selfMs, g_frameMode == MODE_REPLACEMENT ? g_msSum / g_frames - selfMs : 0.0);   // v1.3.1
    g_frames = 0; g_msSum = 0; g_msMax = 0; g_visitsSum = g_activeSum = 0;
    g_selfTicksSum = 0;                                                                  // v1.3.1
    g_cmpFrames = g_cmpMismatchFrames = g_cmpSkipped = g_fallbacks = 0;
    g_windowStart = now;
}

// v1.2: Ctrl+Shift+F9 cycles the allowed modes; switches only between frames
// v1.3: Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT directly (A/B timing)
static bool g_hotkey2Down;                        // v1.3
// v1.3.1: audible and visible mode cue
static DWORD WINAPI BeepThread(LPVOID p)
{
    int mode = (int)(INT_PTR)p;
    if (mode == MODE_REPLACEMENT) Beep(1200, 180);                 // high: REPLACEMENT
    else if (mode == MODE_ORIGINAL) Beep(500, 180);                // low: ORIGINAL
    else { Beep(800, 120); Sleep(60); Beep(800, 120); }           // two mid: COMPARE
    return 0;
}
static BOOL CALLBACK FindGameWindow(HWND w, LPARAM)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(w) && GetWindow(w, GW_OWNER) == NULL) {
        g_gameWnd = w;
        return FALSE;
    }
    return TRUE;
}
static void ShowMode(int mode, bool beep)
{
    if (!g_gameWnd) {
        EnumWindows(FindGameWindow, 0);
        if (g_gameWnd) GetWindowTextA(g_gameWnd, g_baseTitle, sizeof(g_baseTitle));
    }
    if (g_gameWnd) {
        char t[320];
        _snprintf_s(t, sizeof(t), _TRUNCATE, "%s [X3Perf: %s]", g_baseTitle, MODE_NAMES[mode]);
        SetWindowTextA(g_gameWnd, t);
    }
    if (beep) {
        HANDLE h = CreateThread(NULL, 0, BeepThread, (LPVOID)(INT_PTR)mode, 0, NULL);
        if (h) CloseHandle(h);
    }
}

static void SwitchMode(ULONGLONG now, int next)   // v1.3: shared by both hotkeys
{
    FlushWindow(now);                             // close the window under the old mode
    g_mode = next;
    Log(g_log, "# %.1f s: mode switched to %s\n", (now - g_startTick) / 1000.0, MODE_NAMES[g_mode]);
    ShowMode(g_mode, true);                       // v1.3.1
}
static void PollHotkey(ULONGLONG now)
{
    bool mods = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    bool down = mods && (GetAsyncKeyState(VK_F9) & 0x8000);
    if (down && !g_hotkeyDown) {
        int next = (g_mode + 1) % 3;
        if (next == MODE_REPLACEMENT && !g_allowReplacement) next = MODE_ORIGINAL;
        SwitchMode(now, next);
    }
    g_hotkeyDown = down;
    bool down2 = mods && (GetAsyncKeyState(VK_F10) & 0x8000);   // v1.3
    if (down2 && !g_hotkey2Down && g_allowReplacement)
        SwitchMode(now, g_mode == MODE_REPLACEMENT ? MODE_ORIGINAL : MODE_REPLACEMENT);
    g_hotkey2Down = down2;
}

static void __cdecl Hook_Driver(void)
{
    ULONGLONG now = GetTickCount64();
    static bool labelled = false;                 // v1.3.1: label the window on the first frame
    if (!labelled) { labelled = true; ShowMode(g_mode, true); }
    PollHotkey(now);
    if (g_mode != g_frameMode) { FlushWindow(now); g_frameMode = g_mode; }
    g_frameNo++;
    bool sampleFrame = MathLabFrame(now);         // v1.4: math lab (bench runs here, outside the timed walk)

    g_visits = 0; g_active = 0; g_selfTicks = 0;   // v1.3.1: reset per-node timing
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((DriverFn)g_trampDriver)();                  // the driver; top-level visits go through Hook_Visit
    QueryPerformanceCounter(&t1);
    if (sampleFrame) return;                      // v1.4: sampling slows this frame: keep it out of timing

    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    g_frames++;
    g_msSum += ms; if (ms > g_msMax) g_msMax = ms;
    g_visitsSum += g_visits; g_activeSum += g_active;
    g_selfTicksSum += g_selfTicks;                    // v1.3.1
    if (g_frameMode == MODE_COMPARE) g_cmpFrames++;
    if (now - g_windowStart >= 1000) FlushWindow(now);
}

// ---------------------------------------------------------------------------
// Patching helpers (unchanged from 1.0)
// ---------------------------------------------------------------------------
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((void*)addr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    return memcmp((const void*)addr, sig, n) == 0;
}

static DWORD MakeTrampoline(DWORD addr, int steal)
{
    BYTE* t = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return 0;
    memcpy(t, (void*)addr, steal);
    t[steal] = 0xE9;
    *(DWORD*)(t + steal + 1) = (addr + steal) - ((DWORD)t + steal + 5);
    FlushInstructionCache(GetCurrentProcess(), t, 32);
    return (DWORD)t;
}

static bool WriteJump(DWORD addr, int steal, DWORD target)
{
    DWORD old;
    if (!VirtualProtect((void*)addr, steal, PAGE_EXECUTE_READWRITE, &old)) return false;
    BYTE* p = (BYTE*)addr;
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = target - (addr + 5);
    for (int i = 5; i < steal; i++) p[i] = 0x90;
    VirtualProtect((void*)addr, steal, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, steal);
    return true;
}

#define MAX_THREADS 512
static HANDLE g_suspended[MAX_THREADS];
static int    g_numSuspended;

static void ResumeAll(void)
{
    for (int i = 0; i < g_numSuspended; i++) { ResumeThread(g_suspended[i]); CloseHandle(g_suspended[i]); }
    g_numSuspended = 0;
}

static bool InRange(DWORD eip, DWORD addr, int len) { return eip >= addr && eip < addr + (DWORD)len; }

static bool SuspendOthersSafely(void)
{
    g_numSuspended = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    THREADENTRY32 te; te.dwSize = sizeof(te);
    DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
    bool ok = true;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
            HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
            if (!h) continue;
            if (SuspendThread(h) == (DWORD)-1) { CloseHandle(h); continue; }
            if (g_numSuspended >= MAX_THREADS) { ResumeThread(h); CloseHandle(h); ok = false; break; }
            g_suspended[g_numSuspended++] = h;
            CONTEXT c; c.ContextFlags = CONTEXT_CONTROL;
            if (GetThreadContext(h, &c)) {
                if (InRange(c.Eip, ADDR_DRIVER, STEAL_DRIVER) ||
                    InRange(c.Eip, ADDR_VISIT, STEAL_VISIT) ||
                    InRange(c.Eip, ADDR_SLERP, STEAL_SLERP)) { ok = false; break; }   // v1.4
            }
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    if (!ok) ResumeAll();
    return ok;
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
static void PathNextToDll(char* out, size_t n, const char* name)
{
    if (strchr(name, ':') || name[0] == '\\') { strncpy_s(out, n, name, _TRUNCATE); return; }
    GetModuleFileNameA(g_self, out, (DWORD)n);
    char* slash = strrchr(out, '\\');
    if (slash) slash[1] = 0; else out[0] = 0;
    strncat_s(out, n, name, _TRUNCATE);
}

static int ParseMode(const char* s)                // v1.2
{
    if (!_stricmp(s, "COMPARE")) return MODE_COMPARE;
    if (!_stricmp(s, "REPLACEMENT")) return MODE_REPLACEMENT;
    return MODE_ORIGINAL;
}

static DWORD WINAPI InstallThread(LPVOID)
{
    char ini[MAX_PATH], name[MAX_PATH], path[MAX_PATH], modeStr[32];
    PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
    GetPrivateProfileStringA("X3Perf", "Mode", "ORIGINAL", modeStr, sizeof(modeStr), ini);   // v1.2
    g_allowReplacement = GetPrivateProfileIntA("X3Perf", "AllowReplacement", 0, ini);         // v1.2
    g_maxMismatchDetails = GetPrivateProfileIntA("X3Perf", "MaxMismatchDetails", 50, ini);    // v1.2
    g_mathLab      = GetPrivateProfileIntA("X3Perf", "MathLab", 1, ini);                       // v1.4
    g_sampleEvery  = GetPrivateProfileIntA("X3Perf", "SampleEverySeconds", 10, ini);           // v1.4
    g_maxSamples   = GetPrivateProfileIntA("X3Perf", "MaxSamples", 50000, ini);                // v1.4
    g_benchSamples = GetPrivateProfileIntA("X3Perf", "BenchSamples", 4000, ini);               // v1.4
    if (g_sampleEvery < 1) g_sampleEvery = 1;
    if (g_maxSamples < 64) g_maxSamples = 64;
    if (g_benchSamples > g_maxSamples) g_benchSamples = g_maxSamples;
    g_mode = ParseMode(modeStr);
    if (g_mode == MODE_REPLACEMENT && !g_allowReplacement) g_mode = MODE_ORIGINAL;
    g_frameMode = g_mode;

    GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_log = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CompareFile", "X3Perf-compare.log", name, sizeof(name), ini);  // v1.2
    PathNextToDll(path, sizeof(path), name);
    g_cmpLog = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "MathFile", "X3Perf-math.log", name, sizeof(name), ini);   // v1.4
    PathNextToDll(path, sizeof(path), name);
    if (g_mathLab) g_mathLog = _fsopen(path, "a", _SH_DENYWR);

    SYSTEMTIME st; GetLocalTime(&st);
    Log(g_log, "# X3Perf 1.4 session %04d-%02d-%02d %02d:%02d:%02d, Mode=%s, AllowReplacement=%d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, MODE_NAMES[g_mode], g_allowReplacement);
    Log(g_cmpLog, "# X3Perf 1.4 compare session %04d-%02d-%02d %02d:%02d:%02d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    if ((DWORD)GetModuleHandleA(NULL) != 0x00400000) { Log(g_log, "# ABORT: game image not at 0x400000\n"); return 0; }
    if (!BytesMatch(ADDR_DRIVER, SIG_DRIVER, sizeof(SIG_DRIVER))) { Log(g_log, "# ABORT: bytes at 0x48FDF0 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }
    if (!BytesMatch(ADDR_VISIT, SIG_VISIT, sizeof(SIG_VISIT)))    { Log(g_log, "# ABORT: bytes at 0x48FB50-0x48FB89 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }

    // v1.4: CPU features, implementations, math-lab buffers
    DetectCpu();
    InitImpls();
    Log(g_log, "# CPU: SSE=%d SSE2=%d SSE3=%d SSE4.1=%d SSE4.2=%d AVX=%d AVX2=%d FMA=%d AVX-512F=%d OS-AVX=%d\n",
        g_hasSSE, g_hasSSE2, g_hasSSE3, g_hasSSE41, g_hasSSE42, g_hasAVX, g_hasAVX2, g_hasFMA, g_hasAVX512F, g_osAVX);
    if (g_mathLab) {
        Log(g_mathLog, "# X3Perf 1.4 math session %04d-%02d-%02d %02d:%02d:%02d, SampleEverySeconds=%d, MaxSamples=%d, BenchSamples=%d\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, g_sampleEvery, g_maxSamples, g_benchSamples);
        Log(g_mathLog, "# CPU: SSE=%d SSE2=%d SSE3=%d SSE4.1=%d SSE4.2=%d AVX=%d AVX2=%d FMA=%d AVX-512F=%d OS-AVX=%d\n",
            g_hasSSE, g_hasSSE2, g_hasSSE3, g_hasSSE41, g_hasSSE42, g_hasAVX, g_hasAVX2, g_hasFMA, g_hasAVX512F, g_osAVX);
        for (int i = 0; i < NUM_IMPLS; i++)
            Log(g_mathLog, "# impl %-8s %s%s\n", g_impls[i].name, g_impls[i].avail ? "available" : "SKIPPED: ",
                g_impls[i].avail ? "" : g_impls[i].why);
        g_samples   = (SlerpIn*)VirtualAlloc(NULL, sizeof(SlerpIn) * g_maxSamples, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_sampleOut = (int (*)[4])VirtualAlloc(NULL, 16 * g_maxSamples, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_scratch   = (int (*)[4])VirtualAlloc(NULL, 16 * g_maxSamples, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_samples || !g_sampleOut || !g_scratch) { g_mathLab = 0; Log(g_mathLog, "# math lab disabled: out of memory\n"); }
        else if (!BytesMatch(ADDR_SLERP, SIG_SLERP, sizeof(SIG_SLERP))) {
            g_mathLab = 0; Log(g_mathLog, "# math lab disabled: bytes at 0x4F2240 differ - slerp not hooked\n");
        }
    }

    QueryPerformanceFrequency(&g_qpf);
    {   // v1.3.1: calibrate the CPU timestamp counter against QPC (~200 ms)
        LARGE_INTEGER q0, q1; QueryPerformanceCounter(&q0);
        unsigned __int64 c0 = __rdtsc();
        Sleep(200);
        unsigned __int64 c1 = __rdtsc(); QueryPerformanceCounter(&q1);
        double ms = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
        g_tscPerMs = ms > 0 ? (double)(c1 - c0) / ms : 0;
        Log(g_log, "# TSC calibration: %.0f ticks per ms\n", g_tscPerMs);
    }
    g_dry.reserve(65536); g_live.reserve(65536);  // v1.2
    g_trampDriver = MakeTrampoline(ADDR_DRIVER, STEAL_DRIVER);
    g_trampVisit  = MakeTrampoline(ADDR_VISIT, STEAL_VISIT);
    if (!g_trampDriver || !g_trampVisit) { Log(g_log, "# ABORT: could not allocate trampolines\n"); return 0; }
    DWORD slerpTramp = 0;                                                      // v1.4
    if (g_mathLab) {
        slerpTramp = MakeTrampoline(ADDR_SLERP, STEAL_SLERP);
        if (!slerpTramp) { g_mathLab = 0; Log(g_mathLog, "# math lab disabled: no trampoline\n"); }
    }

    bool suspended = false;
    for (int tries = 0; tries < 200 && !suspended; tries++) {
        suspended = SuspendOthersSafely();
        if (!suspended) Sleep(5);
    }
    if (!suspended) { Log(g_log, "# ABORT: could not find a safe moment to patch\n"); return 0; }

    g_startTick = g_windowStart = GetTickCount64();
    bool ok = WriteJump(ADDR_DRIVER, STEAL_DRIVER, (DWORD)&Hook_Driver);
    if (ok) ok = WriteJump(ADDR_VISIT, STEAL_VISIT, (DWORD)&Hook_Visit);   // v1.2: always (needed by every mode)
    if (ok && g_mathLab) {                                                     // v1.4
        g_trampSlerp = slerpTramp;
        ok = WriteJump(ADDR_SLERP, STEAL_SLERP, (DWORD)&Hook_Slerp);
    }
    ResumeAll();

    if (!ok) { Log(g_log, "# ERROR: patch write failed\n"); return 0; }
    Log(g_log, "# hooks installed. Ctrl+Shift+F9 cycles ORIGINAL -> COMPARE%s%s\n",
        g_allowReplacement ? " -> REPLACEMENT" : " (REPLACEMENT disabled)",
        g_allowReplacement ? "; Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT" : "");   // v1.3
    Log(g_log, "# math lab: %s\n", g_mathLab ? "on (see X3Perf-math.log)" : "off");   // v1.4
    Log(g_log, "seconds,mode,frames,walk_ms_avg,walk_ms_max,visits_avg,active_avg,compare_frames,compare_mismatched_roots,compare_skipped_roots,depth_fallbacks,pernode_work_ms_avg,traversal_ms_avg\n");
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = h;
        DisableThreadLibraryCalls(h);
        HANDLE t = CreateThread(NULL, 0, InstallThread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;   // hooks stay until the game exits; restart the game to remove them
}
