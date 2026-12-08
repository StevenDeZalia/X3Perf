// X3Perf.dll - measurement-only hooks for X3: Terran Conflict 3.4 (Steam build)
// Version 1.0 (measurement build 1), 2026-12-07. FROZEN: do not edit.
// Later versions live in subfolders (1.1\, ...) with their own version history.
//
// Target: X3TC.exe SHA-256 17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4
// Purpose (Priority 9, "instrument before replacing"): measure the per-frame
// universe walk found by profiling. Nothing about the game's behaviour is
// changed: the hooks count and time, then run the original code unmodified.
//
//   0x0048FDF0  walk driver, called once per frame from the main loop (0x404AEE)
//   0x0048FB50  recursive per-object visit (__thiscall, ECX = object)
//   0x00604708  number of objects the walk collected this frame (max 1024)
//
// Safety rule from the project plan: if the code bytes at either address are
// not exactly what we expect, NOTHING is patched and the reason is logged.
//
// Build as 32-bit (x86) only. See README.md.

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

// ---------------------------------------------------------------------------
// Target addresses and expected bytes (from X3TC.exe 3.4, fixed base 0x400000)
// ---------------------------------------------------------------------------
static const DWORD ADDR_DRIVER    = 0x0048FDF0;
static const DWORD ADDR_VISIT     = 0x0048FB50;
static const DWORD ADDR_COLLECTED = 0x00604708;

// mov eax,[0x60464C] / push ebx / push esi / mov esi,[eax+28h] / xor ebx,ebx / cmp [esi],ebx / push edi / mov ...
static const BYTE SIG_DRIVER[] = { 0xA1,0x4C,0x46,0x60,0x00, 0x53, 0x56, 0x8B,0x70,0x28,
                                   0x33,0xDB, 0x39,0x1E, 0x57, 0x89 };
// push -1 / mov eax,fs:[0] / push 0x5304D0 / push eax / mov fs:[0],esp / sub esp,20h
static const BYTE SIG_VISIT[]  = { 0x6A,0xFF, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x68,0xD0,0x04,0x53,0x00,
                                   0x50, 0x64,0x89,0x25,0x00,0x00,0x00,0x00, 0x83,0xEC,0x20 };

// Whole instructions moved into the trampolines. Both are position-independent.
static const int STEAL_DRIVER = 5;  // mov eax,[0x60464C]
static const int STEAL_VISIT  = 8;  // push -1 ; mov eax,fs:[0]

// ---------------------------------------------------------------------------
// State. Everything below is touched only by the game's main thread, except
// during installation (when all other threads are suspended).
// ---------------------------------------------------------------------------
static HMODULE g_self;
static FILE*   g_log;
static int     g_countVisits = 1;

static DWORD g_trampDriver;   // address of driver trampoline
static DWORD g_trampVisit;    // address of visit trampoline

// per-frame counters, written by the naked visit hook
static volatile LONG g_visits;
static volatile LONG g_linked;    // objects with field +0x258 set and flag 0x200 clear
static volatile LONG g_flagged;   // objects with flag 0x1000 set

// per-second accumulators
static LARGE_INTEGER g_qpf;
static ULONGLONG g_startTick, g_windowStart;
static DWORD  g_frames;
static double g_msSum, g_msMax;
static ULONGLONG g_visitsSum, g_linkedSum, g_flaggedSum, g_collectedSum;
static LONG   g_visitsMax;
static DWORD  g_capHits;

static void Log(const char* fmt, ...)
{
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fflush(g_log);
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
typedef void (__cdecl *DriverFn)(void);

static void FlushWindow(ULONGLONG now)
{
    if (g_frames == 0) return;
    double secs = (now - g_startTick) / 1000.0;
    Log("%.1f,%lu,%.3f,%.3f,%.0f,%ld,%.0f,%.0f,%.0f,%lu\n",
        secs, g_frames,
        g_msSum / g_frames, g_msMax,
        (double)g_visitsSum / g_frames, g_visitsMax,
        (double)g_linkedSum / g_frames,
        (double)g_flaggedSum / g_frames,
        (double)g_collectedSum / g_frames,
        g_capHits);
    g_frames = 0; g_msSum = 0; g_msMax = 0;
    g_visitsSum = g_linkedSum = g_flaggedSum = g_collectedSum = 0;
    g_visitsMax = 0; g_capHits = 0;
    g_windowStart = now;
}

static void __cdecl Hook_Driver(void)
{
    g_visits = 0; g_linked = 0; g_flagged = 0;

    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((DriverFn)g_trampDriver)();               // the original walk, unchanged
    QueryPerformanceCounter(&t1);

    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    LONG collected = *(volatile LONG*)ADDR_COLLECTED;

    g_frames++;
    g_msSum += ms;
    if (ms > g_msMax) g_msMax = ms;
    g_visitsSum += g_visits;
    if (g_visits > g_visitsMax) g_visitsMax = g_visits;
    g_linkedSum += g_linked;
    g_flaggedSum += g_flagged;
    g_collectedSum += collected;
    if (collected >= 1024) g_capHits++;

    ULONGLONG now = GetTickCount64();
    if (now - g_windowStart >= 1000) FlushWindow(now);
}

// Runs at the entry of every per-object visit (ECX = object). It only reads
// the same fields the original reads first, bumps counters, and jumps on.
__declspec(naked) static void Hook_Visit(void)
{
    __asm {
        add  dword ptr [g_visits], 1
        cmp  dword ptr [ecx + 0x258], 0
        je   no_link
        test dword ptr [ecx + 0x1F4], 0x200
        jnz  no_link
        add  dword ptr [g_linked], 1
    no_link:
        test dword ptr [ecx + 0x1F4], 0x1000
        jz   no_flag
        add  dword ptr [g_flagged], 1
    no_flag:
        jmp  dword ptr [g_trampVisit]
    }
}

// ---------------------------------------------------------------------------
// Patching helpers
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
    t[steal] = 0xE9;                                    // jmp back after the stolen bytes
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
    for (int i = 5; i < steal; i++) p[i] = 0x90;       // pad with NOPs
    VirtualProtect((void*)addr, steal, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)addr, steal);
    return true;
}

// Suspend every other thread; succeed only if none is executing inside the
// bytes we are about to overwrite. On failure all threads are resumed.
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
                    InRange(c.Eip, ADDR_VISIT, STEAL_VISIT)) { ok = false; break; }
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

static DWORD WINAPI InstallThread(LPVOID)
{
    char ini[MAX_PATH], logName[MAX_PATH], logPath[MAX_PATH];
    PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
    g_countVisits = GetPrivateProfileIntA("X3Perf", "CountVisits", 1, ini);
    GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", logName, sizeof(logName), ini);
    PathNextToDll(logPath, sizeof(logPath), logName);

    g_log = _fsopen(logPath, "a", _SH_DENYWR);
    SYSTEMTIME st; GetLocalTime(&st);
    Log("# X3Perf session %04d-%02d-%02d %02d:%02d:%02d, CountVisits=%d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, g_countVisits);

    if ((DWORD)GetModuleHandleA(NULL) != 0x00400000) { Log("# ABORT: game image not at 0x400000\n"); return 0; }
    if (!BytesMatch(ADDR_DRIVER, SIG_DRIVER, sizeof(SIG_DRIVER))) { Log("# ABORT: bytes at 0x48FDF0 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }
    if (!BytesMatch(ADDR_VISIT, SIG_VISIT, sizeof(SIG_VISIT)))    { Log("# ABORT: bytes at 0x48FB50 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }

    QueryPerformanceFrequency(&g_qpf);
    g_trampDriver = MakeTrampoline(ADDR_DRIVER, STEAL_DRIVER);
    g_trampVisit  = MakeTrampoline(ADDR_VISIT, STEAL_VISIT);
    if (!g_trampDriver || !g_trampVisit) { Log("# ABORT: could not allocate trampolines\n"); return 0; }

    bool suspended = false;
    for (int tries = 0; tries < 200 && !suspended; tries++) {
        suspended = SuspendOthersSafely();
        if (!suspended) Sleep(5);
    }
    if (!suspended) { Log("# ABORT: could not find a safe moment to patch\n"); return 0; }

    g_startTick = g_windowStart = GetTickCount64();
    bool ok = WriteJump(ADDR_DRIVER, STEAL_DRIVER, (DWORD)&Hook_Driver);
    if (ok && g_countVisits) ok = WriteJump(ADDR_VISIT, STEAL_VISIT, (DWORD)&Hook_Visit);
    ResumeAll();

    if (!ok) { Log("# ERROR: patch write failed\n"); return 0; }
    Log("# hooks installed: driver=yes visit=%s\n", g_countVisits ? "yes" : "no");
    Log("seconds,frames,walk_ms_avg,walk_ms_max,visits_avg,visits_max,linked_avg,flagged_avg,collected_avg,frames_at_1024_cap\n");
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
