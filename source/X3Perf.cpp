// X3Perf.dll - hooks for X3: Terran Conflict 3.4 (Steam build)
// Version 1.5: the game's rotation math (quaternion slerp, 0x4F2240) can run on a faster
// path: Exact (C port, bit-identical in 1.4 tests), SSE2 or AVX+FMA, chosen by CPU
// support (Auto) or by hotkey, with a COMPARE option that keeps the game's result and
// logs differences. Spoken mode announcements (Windows speech) instead of beeps.
// Design and measurements: ..\1.4\DESIGN.md, ..\CHANGES.md.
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
//                    Frozen copy: C:\X3Logs\X3Perf\1.4\X3Perf.cpp
//   1.5  2026-12-08  Math path in the game: MathPath = Auto / Exact / SSE2 / AVX / x87
//                    (Auto: AVX+FMA, else SSE2, else the game's x87). MathCompare=1
//                    runs the chosen path AND the game's x87 on every call, uses the
//                    game's result, and logs differences. Hotkeys: Ctrl+Shift+F11
//                    cycles the math path, Ctrl+Shift+F8 toggles math compare.
//                    Speech (SAPI) announces "Walk: ..." / "Math: ..."; beeps if speech
//                    is unavailable or Voice=0. The 1.4 benchmark lab and SSE4.1 path
//                    are removed (results in CHANGES.md). Tagged "v1.5".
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
#include <sapi.h>         // v1.5: Windows speech
#pragma comment(lib, "ole32.lib")   // v1.5
#pragma comment(lib, "sapi.lib")    // v1.5: CLSID_SpVoice / IID_ISpVoice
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
// v1.5: rotation math path + speech (the 1.4 lab code was here; see 1.4 folder)
// ===========================================================================
static const DWORD ADDR_SLERP = 0x004F2240;
// sub esp,4Ch / fild [esp+50h] / push ebx / fld [0x564AF0] / fmul st(1),st
static const BYTE  SIG_SLERP[] = { 0x83,0xEC,0x4C, 0xDB,0x44,0x24,0x50, 0x53,
                                   0xD9,0x05,0xF0,0x4A,0x56,0x00, 0xDC,0xC9 };
static const int   STEAL_SLERP = 7;          // sub esp,4Ch + fild [esp+50h] (stack-relative)

enum { MP_X87 = 0, MP_EXACT = 1, MP_SSE2 = 2, MP_AVX = 3, MP_AUTO = 4 };
static const char* MP_NAMES[]  = { "x87", "Exact", "SSE2", "AVX", "Auto" };
static const char* MP_SPOKEN[] = { "x 87", "Exact", "S S E 2", "A V X", "Auto" };
static const char* WALK_SPOKEN[] = { "Original", "Compare", "Replacement" };

static DWORD g_trampSlerp;
static bool  g_mathOk;                       // slerp hooked
static int   g_mathPath = MP_AUTO;           // requested path (may be MP_AUTO)
static volatile LONG g_mathActive = MP_X87;  // path the hook uses (never MP_AUTO)
static int   g_mathCompare = 1;              // requested compare setting
static volatile LONG g_mathCompareActive;    // what the hook uses
static volatile LONG g_slerpCalls;           // calls since the last driver call
static ULONGLONG g_slerpSum; static DWORD g_slerpFrames;
static ULONGLONG g_mcCalls, g_mcDiffValues, g_mcOver1; static LONG g_mcMaxDiff;
static bool  g_hasSSE2, g_hasSSE3, g_hasSSE41, g_hasSSE42, g_hasAVX, g_hasFMA, g_hasAVX2, g_hasAVX512F, g_osAVX;
static bool  g_hotkey3Down, g_hotkey4Down;
static int   g_voice = 1;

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

static bool PathAvailable(int p)
{
    switch (p) {
    case MP_X87: case MP_EXACT: case MP_AUTO: return true;
    case MP_SSE2: return g_hasSSE2;
    case MP_AVX:  return g_hasAVX && g_hasAVX2 && g_hasFMA && g_osAVX;
    }
    return false;
}
static int ResolvePath(int p)                 // Auto: AVX+FMA, else SSE2, else the game's x87
{
    if (p != MP_AUTO) return PathAvailable(p) ? p : MP_X87;
    if (PathAvailable(MP_AVX))  return MP_AVX;
    if (PathAvailable(MP_SSE2)) return MP_SSE2;
    return MP_X87;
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

static inline void RunPath(int p, const int* a, const int* b, int t, int* out)
{
    if (p == MP_AVX)        Slerp1_AVXFMA(a, b, t, out);
    else if (p == MP_SSE2)  Slerp1_SSE2(a, b, t, out);
    else                    Slerp1_PortX87(a, b, t, out);   // MP_EXACT
}

static void __cdecl MathDispatch(const int* a, const int* b, int t, int* out)
{
    int p = g_mathActive;
    if (g_mathCompareActive) {
        int fast[4];
        RunPath(p, a, b, t, fast);              // inputs fully read before anything is written
        CallOrigSlerp(a, b, out, t);            // the game's own result is the one the game gets
        g_mcCalls++;
        for (int k = 0; k < 4; k++) {
            LONG d = fast[k] - out[k];
            if (d < 0) d = -d;
            if (d) { g_mcDiffValues++; if (d > 1) g_mcOver1++; if (d > g_mcMaxDiff) g_mcMaxDiff = d; }
        }
        return;
    }
    RunPath(p, a, b, t, out);
}

// Entry: [esp]=return, [esp+4]=t (caller pops), EDI=A, ECX=B, ESI=out.
__declspec(naked) static void Hook_Slerp(void)
{
    __asm {
        add  dword ptr [g_slerpCalls], 1
        cmp  dword ptr [g_mathActive], 0      ; MP_X87: the game's own function
        jne  ours
        jmp  dword ptr [g_trampSlerp]
    ours:
        push esi                              ; out
        push dword ptr [esp + 8]              ; t
        push ecx                              ; B
        push edi                              ; A
        call MathDispatch
        add  esp, 16
        ret
    }
}

// --- speech: a background thread owns the SAPI voice; Announce() never blocks ---
static HANDLE g_speechEvent;
static CRITICAL_SECTION g_speechCs;
static wchar_t g_speechText[200];
static volatile LONG g_speechState;          // 0 starting, 1 ready, -1 unavailable

static DWORD WINAPI SpeechThread(LPVOID)
{
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) { g_speechState = -1; return 0; }
    ISpVoice* v = NULL;
    if (FAILED(CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_ALL, IID_ISpVoice, (void**)&v)) || !v) {
        g_speechState = -1; CoUninitialize(); return 0;
    }
    g_speechState = 1;
    for (;;) {
        WaitForSingleObject(g_speechEvent, INFINITE);
        wchar_t txt[200];
        EnterCriticalSection(&g_speechCs);
        wcscpy_s(txt, 200, g_speechText);
        LeaveCriticalSection(&g_speechCs);
        v->Speak(txt, SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, NULL);   // newest replaces older
    }
}

static DWORD WINAPI BeepThread(LPVOID p)      // fallback when speech is off or unavailable
{
    int kind = (int)(INT_PTR)p;               // 0..2 walk modes, 10 = math change
    if (kind == MODE_REPLACEMENT) Beep(1200, 180);
    else if (kind == MODE_ORIGINAL) Beep(500, 180);
    else if (kind == MODE_COMPARE) { Beep(800, 120); Sleep(60); Beep(800, 120); }
    else { Beep(900, 70); Sleep(40); Beep(900, 70); Sleep(40); Beep(900, 70); }
    return 0;
}

static void Announce(const char* text, int beepKind)
{
    if (g_voice && g_speechEvent && g_speechState >= 0) {
        EnterCriticalSection(&g_speechCs);
        MultiByteToWideChar(CP_ACP, 0, text, -1, g_speechText, 200);
        LeaveCriticalSection(&g_speechCs);
        SetEvent(g_speechEvent);
    } else {
        HANDLE h = CreateThread(NULL, 0, BeepThread, (LPVOID)(INT_PTR)beepKind, 0, NULL);
        if (h) CloseHandle(h);
    }
}

static void MathSpoken(char* buf, size_t n)
{
    if (g_mathPath == MP_AUTO)
        _snprintf_s(buf, n, _TRUNCATE, "Math: Auto, %s", MP_SPOKEN[g_mathActive]);
    else
        _snprintf_s(buf, n, _TRUNCATE, "Math: %s", MP_SPOKEN[g_mathPath]);
}

typedef void (__cdecl *DriverFn)(void);

static void FlushWindow(ULONGLONG now)
{
    if (g_frames == 0) { g_windowStart = now; return; }
    double secs = (now - g_startTick) / 1000.0;
    double selfMs = g_tscPerMs > 0 ? (double)g_selfTicksSum / g_tscPerMs / g_frames : 0;   // v1.3.1
    Log(g_log, "%.1f,%s,%lu,%.3f,%.3f,%.0f,%.0f,%lu,%lu,%lu,%lu,%.3f,%.3f,%s,%d,%.0f,%I64u,%I64u,%ld,%I64u\n",
        secs, MODE_NAMES[g_frameMode], g_frames, g_msSum / g_frames, g_msMax,
        (double)g_visitsSum / g_frames, (double)g_activeSum / g_frames,
        g_cmpFrames, g_cmpMismatchFrames, g_cmpSkipped, g_fallbacks,
        selfMs, g_frameMode == MODE_REPLACEMENT ? g_msSum / g_frames - selfMs : 0.0,   // v1.3.1
        MP_NAMES[g_mathActive], (int)g_mathCompareActive,                                // v1.5
        g_slerpFrames ? (double)g_slerpSum / g_slerpFrames : 0.0,
        g_mcCalls, g_mcDiffValues, g_mcMaxDiff, g_mcOver1);
    g_frames = 0; g_msSum = 0; g_msMax = 0; g_visitsSum = g_activeSum = 0;
    g_selfTicksSum = 0;                                                                  // v1.3.1
    g_cmpFrames = g_cmpMismatchFrames = g_cmpSkipped = g_fallbacks = 0;
    g_slerpSum = 0; g_slerpFrames = 0;                                                   // v1.5
    g_mcCalls = g_mcDiffValues = g_mcOver1 = 0; g_mcMaxDiff = 0;                         // v1.5
    g_windowStart = now;
}

// v1.2: Ctrl+Shift+F9 cycles the allowed modes; switches only between frames
// v1.3: Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT directly (A/B timing)
static bool g_hotkey2Down;                        // v1.3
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
// v1.5: window title shows both walk mode and math path
static void UpdateTitle(void)
{
    if (!g_gameWnd) {
        EnumWindows(FindGameWindow, 0);
        if (g_gameWnd) GetWindowTextA(g_gameWnd, g_baseTitle, sizeof(g_baseTitle));
    }
    if (!g_gameWnd) return;
    char t[400], math[40];
    if (g_mathPath == MP_AUTO) _snprintf_s(math, sizeof(math), _TRUNCATE, "AUTO-%s", MP_NAMES[g_mathActive]);
    else _snprintf_s(math, sizeof(math), _TRUNCATE, "%s", MP_NAMES[g_mathPath]);
    _snprintf_s(t, sizeof(t), _TRUNCATE, "%s [X3Perf: Walk %s | Math %s%s]", g_baseTitle,
                MODE_NAMES[g_mode], math, g_mathCompareActive ? " (compare)" : "");
    SetWindowTextA(g_gameWnd, t);
}

static void SwitchMode(ULONGLONG now, int next)   // v1.3: walk mode, shared by both walk hotkeys
{
    FlushWindow(now);                             // close the window under the old mode
    g_mode = next;
    Log(g_log, "# %.1f s: mode switched to %s\n", (now - g_startTick) / 1000.0, MODE_NAMES[g_mode]);
    UpdateTitle();                                                    // v1.5
    char say[64]; _snprintf_s(say, sizeof(say), _TRUNCATE, "Walk: %s", WALK_SPOKEN[g_mode]);
    Announce(say, g_mode);                                            // v1.5
}
static void SwitchMath(ULONGLONG now, int next) // v1.5
{
    FlushWindow(now);
    g_mathPath = next;
    g_mathActive = ResolvePath(next);
    Log(g_log, "# %.1f s: math path %s (running %s)\n", (now - g_startTick) / 1000.0,
        MP_NAMES[g_mathPath], MP_NAMES[g_mathActive]);
    UpdateTitle();
    char say[64]; MathSpoken(say, sizeof(say));
    Announce(say, 10);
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
    if (!g_mathOk) return;
    bool down3 = mods && (GetAsyncKeyState(VK_F11) & 0x8000);   // v1.5: cycle math path
    if (down3 && !g_hotkey3Down) {
        int next = g_mathPath;
        do { next = (next + 1) % 5; } while (!PathAvailable(next));
        SwitchMath(now, next);
    }
    g_hotkey3Down = down3;
    bool down4 = mods && (GetAsyncKeyState(VK_F8) & 0x8000);    // v1.5: toggle math compare
    if (down4 && !g_hotkey4Down) {
        FlushWindow(now);
        g_mathCompare = !g_mathCompare;
        g_mathCompareActive = g_mathCompare;
        Log(g_log, "# %.1f s: math compare %s\n", (now - g_startTick) / 1000.0, g_mathCompare ? "ON" : "OFF");
        UpdateTitle();
        Announce(g_mathCompare ? "Math compare on" : "Math compare off", 10);
    }
    g_hotkey4Down = down4;
}

static void __cdecl Hook_Driver(void)
{
    ULONGLONG now = GetTickCount64();
    static bool labelled = false;                 // v1.3.1/v1.5: label the window and announce on the first frame
    if (!labelled) {
        labelled = true;
        UpdateTitle();
        char say[160], math[64];
        MathSpoken(math, sizeof(math));
        _snprintf_s(say, sizeof(say), _TRUNCATE, "X 3 Perf ready. Walk: %s. %s.%s", WALK_SPOKEN[g_mode],
                    g_mathOk ? math : "Math: off", g_mathOk && g_mathCompareActive ? " Compare on." : "");
        Announce(say, g_mode);
    }
    PollHotkey(now);
    if (g_mode != g_frameMode) { FlushWindow(now); g_frameMode = g_mode; }
    g_frameNo++;
    g_slerpSum += g_slerpCalls; g_slerpFrames++; g_slerpCalls = 0;   // v1.5: rotation calls per frame

    g_visits = 0; g_active = 0; g_selfTicks = 0;   // v1.3.1: reset per-node timing
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((DriverFn)g_trampDriver)();                  // the driver; top-level visits go through Hook_Visit
    QueryPerformanceCounter(&t1);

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
                    InRange(c.Eip, ADDR_SLERP, STEAL_SLERP)) { ok = false; break; }   // v1.4/v1.5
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

static int ParseMathPath(const char* s)       // v1.5
{
    for (int i = 0; i < 5; i++) if (!_stricmp(s, MP_NAMES[i])) return i;
    return MP_AUTO;
}

static DWORD WINAPI InstallThread(LPVOID)
{
    char ini[MAX_PATH], name[MAX_PATH], path[MAX_PATH], modeStr[32], mathStr[32];
    PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
    GetPrivateProfileStringA("X3Perf", "Mode", "ORIGINAL", modeStr, sizeof(modeStr), ini);   // v1.2
    g_allowReplacement = GetPrivateProfileIntA("X3Perf", "AllowReplacement", 0, ini);         // v1.2
    g_maxMismatchDetails = GetPrivateProfileIntA("X3Perf", "MaxMismatchDetails", 50, ini);    // v1.2
    GetPrivateProfileStringA("X3Perf", "MathPath", "Auto", mathStr, sizeof(mathStr), ini);    // v1.5
    g_mathCompare = GetPrivateProfileIntA("X3Perf", "MathCompare", 1, ini);                    // v1.5
    g_voice       = GetPrivateProfileIntA("X3Perf", "Voice", 1, ini);                          // v1.5
    g_mode = ParseMode(modeStr);
    if (g_mode == MODE_REPLACEMENT && !g_allowReplacement) g_mode = MODE_ORIGINAL;
    g_frameMode = g_mode;

    GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_log = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CompareFile", "X3Perf-compare.log", name, sizeof(name), ini);  // v1.2
    PathNextToDll(path, sizeof(path), name);
    g_cmpLog = _fsopen(path, "a", _SH_DENYWR);

    SYSTEMTIME st; GetLocalTime(&st);
    Log(g_log, "# X3Perf 1.5 session %04d-%02d-%02d %02d:%02d:%02d, Mode=%s, AllowReplacement=%d, MathPath=%s, MathCompare=%d, Voice=%d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, MODE_NAMES[g_mode], g_allowReplacement,
        mathStr, g_mathCompare, g_voice);
    Log(g_cmpLog, "# X3Perf 1.5 compare session %04d-%02d-%02d %02d:%02d:%02d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    if ((DWORD)GetModuleHandleA(NULL) != 0x00400000) { Log(g_log, "# ABORT: game image not at 0x400000\n"); return 0; }
    if (!BytesMatch(ADDR_DRIVER, SIG_DRIVER, sizeof(SIG_DRIVER))) { Log(g_log, "# ABORT: bytes at 0x48FDF0 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }
    if (!BytesMatch(ADDR_VISIT, SIG_VISIT, sizeof(SIG_VISIT)))    { Log(g_log, "# ABORT: bytes at 0x48FB50-0x48FB89 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }

    // v1.4/v1.5: CPU features and math path
    DetectCpu();
    Log(g_log, "# CPU: SSE=%d SSE2=%d SSE3=%d SSE4.1=%d SSE4.2=%d AVX=%d AVX2=%d FMA=%d AVX-512F=%d OS-AVX=%d\n",
        g_hasSSE, g_hasSSE2, g_hasSSE3, g_hasSSE41, g_hasSSE42, g_hasAVX, g_hasAVX2, g_hasFMA, g_hasAVX512F, g_osAVX);
    g_mathPath = ParseMathPath(mathStr);
    g_mathActive = ResolvePath(g_mathPath);
    g_mathCompareActive = g_mathCompare;
    g_mathOk = BytesMatch(ADDR_SLERP, SIG_SLERP, sizeof(SIG_SLERP));
    if (!g_mathOk) { g_mathActive = MP_X87; Log(g_log, "# math path disabled: bytes at 0x4F2240 differ - slerp not hooked\n"); }
    Log(g_log, "# math path available: x87=1 Exact=1 SSE2=%d AVX=%d; requested %s, running %s\n",
        PathAvailable(MP_SSE2), PathAvailable(MP_AVX), MP_NAMES[g_mathPath], MP_NAMES[g_mathActive]);

    // v1.5: speech thread (falls back to beeps if speech is unavailable)
    if (g_voice) {
        InitializeCriticalSection(&g_speechCs);
        g_speechEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
        HANDLE th = g_speechEvent ? CreateThread(NULL, 0, SpeechThread, NULL, 0, NULL) : NULL;
        if (th) CloseHandle(th); else g_speechState = -1;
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
    DWORD slerpTramp = 0;                                                      // v1.5
    if (g_mathOk) {
        slerpTramp = MakeTrampoline(ADDR_SLERP, STEAL_SLERP);
        if (!slerpTramp) { g_mathOk = false; g_mathActive = MP_X87; Log(g_log, "# math path disabled: no trampoline\n"); }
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
    if (ok && g_mathOk) {                                                      // v1.5
        g_trampSlerp = slerpTramp;
        ok = WriteJump(ADDR_SLERP, STEAL_SLERP, (DWORD)&Hook_Slerp);
    }
    ResumeAll();

    if (!ok) { Log(g_log, "# ERROR: patch write failed\n"); return 0; }
    Log(g_log, "# hooks installed. Walk: Ctrl+Shift+F9 cycles, Ctrl+Shift+F10 ORIGINAL<->REPLACEMENT. "
               "Math: Ctrl+Shift+F11 cycles path, Ctrl+Shift+F8 toggles compare.\n");
    Log(g_log, "seconds,mode,frames,walk_ms_avg,walk_ms_max,visits_avg,active_avg,compare_frames,compare_mismatched_roots,"
               "compare_skipped_roots,depth_fallbacks,pernode_work_ms_avg,traversal_ms_avg,"
               "math_path,math_compare,rotation_calls_per_frame,math_cmp_calls,math_cmp_diff_values,math_cmp_max_diff,math_cmp_diffs_over_1\n");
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
