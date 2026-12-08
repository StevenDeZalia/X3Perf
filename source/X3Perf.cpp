// X3Perf.dll - measurement-only hooks for X3: Terran Conflict 3.4 (Steam build)
// Version 1.1 (measurement build 2): per-second walk timing + periodic census of the walk.
//
// VERSION HISTORY
//   1.0  2026-12-07  Per-frame timing of the universe walk; visit/linked/flagged
//                    counters per frame. Frozen copy: C:\X3Logs\X3Perf\X3Perf.cpp
//   1.1  2026-12-07  Census every N seconds on two consecutive frames: link
//                    targets by game-object class, link changes frame-to-frame
//                    and over ~10 s, idle (skippable) nodes. Guarded reads.
//                    Census frames excluded from timing. Needs /EHsc.
//                    Every line or block that differs from 1.0 is tagged "v1.1".
//
// Target: X3TC.exe SHA-256 17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4
// Nothing about the game's behaviour is changed: the hooks read, count and
// time, then run the original code unmodified.
//
//   0x0048FDF0  walk driver, called once per frame from the main loop (0x404AEE)
//   0x0048FB50  recursive per-node visit (__thiscall, ECX = node)
//   0x0060464C  pointer to the structure the walk belongs to; +0x80 = its id hash
//   0x00604640  game world; +0x14 = object-id hash (used by SA_* natives)
//   0x00604708  number of nodes the walk collected this frame (max 1024)
//
// Node fields read (MEDIUM confidence, from machine code): +0x00 next sibling,
// +0x0C child list (sentinel-terminated), +0x1F4 flags, +0x258 link id.
// Game object field read: +0x48 class (WORD, SSTYPE_* per x3kc docs).
//
// Safety rule from the project plan: if the code bytes at either hook address
// are not exactly what we expect, NOTHING is patched and the reason is logged.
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
#include <unordered_map>

// ---------------------------------------------------------------------------
// Target addresses and expected bytes (X3TC.exe 3.4, fixed base 0x400000)
// ---------------------------------------------------------------------------
static const DWORD ADDR_DRIVER    = 0x0048FDF0;
static const DWORD ADDR_VISIT     = 0x0048FB50;
static const DWORD ADDR_COLLECTED = 0x00604708;
// v1.1: tables used by the census lookups
static const DWORD ADDR_SCENEPTR  = 0x0060464C;   // walk's owner; +0x80 = id hash
static const DWORD ADDR_WORLDPTR  = 0x00604640;   // game world; +0x14 = object-id hash

static const BYTE SIG_DRIVER[] = { 0xA1,0x4C,0x46,0x60,0x00, 0x53, 0x56, 0x8B,0x70,0x28,
                                   0x33,0xDB, 0x39,0x1E, 0x57, 0x89 };
static const BYTE SIG_VISIT[]  = { 0x6A,0xFF, 0x64,0xA1,0x00,0x00,0x00,0x00, 0x68,0xD0,0x04,0x53,0x00,
                                   0x50, 0x64,0x89,0x25,0x00,0x00,0x00,0x00, 0x83,0xEC,0x20 };
static const int STEAL_DRIVER = 5;  // mov eax,[0x60464C]
static const int STEAL_VISIT  = 8;  // push -1 ; mov eax,fs:[0]

// v1.1: SSTYPE_* class names from the x3kc documentation
static const char* CLASS_NAMES[32] = {
    "Bullet","Sector","Background","Sun","Planet","Dock","Factory","Ship","Laser","Shield",
    "Missile","WareEnergy","WareNatural","WareBio","WareFood","WareMinerals","WareTech",
    "Asteroid","Warpgate","Camera","Special","Nebula","InStation","Dummy","Command",
    "Cockpit","DataType","ExplosionBody","Debris","DockWreck","FactoryWreck","ShipWreck" };

// ---------------------------------------------------------------------------
// State (main thread only, except during installation)
// ---------------------------------------------------------------------------
static HMODULE g_self;
static FILE*   g_log;
// v1.1: census log and settings
static FILE*   g_census;
static int     g_countVisits = 1;
static int     g_censusEvery = 10;      // seconds; 0 = off

static DWORD g_trampDriver;
static DWORD g_trampVisit;

static volatile LONG g_visits, g_linked, g_flagged;
// v1.1
static volatile LONG g_censusFrame;      // 1 while a census frame is being walked

// per-second accumulators
static LARGE_INTEGER g_qpf;
static ULONGLONG g_startTick, g_windowStart, g_lastCensusTick;
static DWORD  g_frames;
static double g_msSum, g_msMax;
static ULONGLONG g_visitsSum, g_linkedSum, g_flaggedSum, g_collectedSum;
static LONG   g_visitsMax;
static DWORD  g_capHits;

// v1.1: census state
// census state
struct LinkInfo { DWORD link; DWORD target; };
typedef std::unordered_map<DWORD, LinkInfo> LinkMap;
static LinkMap g_cur, g_prevFrame, g_prevCensus;
static int     g_censusStep;            // 0 idle, 1 = first frame of a pair, 2 = second
struct CensusCounts {
    DWORD visits, linked, flagged, idleLeaves, idleWithChildren, notGameObj, unreadable;
    DWORD byClass[33];                  // [32] = class value out of range
};
static CensusCounts g_cc;

// v1.1: Log() now takes the target file (1.0 wrote to one log only)
static void Log(FILE* f, const char* fmt, ...)
{
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fflush(f);
}

// ---------------------------------------------------------------------------
// v1.1: Guarded reads (a bad pointer must never crash the game)
// ---------------------------------------------------------------------------
static bool SafeRead(DWORD addr, DWORD* out)
{
    __try { *out = *(volatile DWORD*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SafeReadW(DWORD addr, WORD* out)
{
    __try { *out = *(volatile WORD*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Same chained-hash layout in both tables: table -> {buckets*, size}; entry -> {next, key, value}
static DWORD HashLookup(DWORD table, DWORD key)
{
    DWORD buckets, size, e, k, v;
    if (!SafeRead(table, &buckets) || !buckets) return 0;
    if (!SafeRead(table + 4, &size) || !size) return 0;
    if (!SafeRead(buckets + ((key & (size - 1)) * 4), &e)) return 0;
    for (int guard = 0; e && guard < 10000; guard++) {
        if (!SafeRead(e + 4, &k)) return 0;
        if (k == key) return SafeRead(e + 8, &v) ? v : 0;
        if (!SafeRead(e, &e)) return 0;
    }
    return 0;
}

static DWORD WalkHashTable(void)
{
    DWORD scene, table;
    if (!SafeRead(ADDR_SCENEPTR, &scene) || !SafeRead(scene + 0x80, &table)) return 0;
    return table;
}
static DWORD GameHashTable(void)
{
    DWORD world, table;
    if (!SafeRead(ADDR_WORLDPTR, &world) || !SafeRead(world + 0x14, &table)) return 0;
    return table;
}

// ---------------------------------------------------------------------------
// v1.1: Census: called for every visited node, only on census frames
// ---------------------------------------------------------------------------
static void __cdecl RecordVisit(DWORD node)
{
    DWORD flags, link, childHead, firstChild = 0;
    g_cc.visits++;
    if (!SafeRead(node + 0x1F4, &flags) || !SafeRead(node + 0x258, &link) ||
        !SafeRead(node + 0x0C, &childHead)) { g_cc.unreadable++; return; }
    bool hasChildren = childHead && SafeRead(childHead, &firstChild) && firstChild != 0;
    bool linked  = link != 0 && !(flags & 0x200);
    bool flagged = (flags & 0x1000) != 0;
    if (flagged) g_cc.flagged++;
    if (!linked && !flagged) { if (hasChildren) g_cc.idleWithChildren++; else g_cc.idleLeaves++; }
    if (!linked) return;

    g_cc.linked++;
    DWORD target = HashLookup(WalkHashTable(), link);
    DWORD gobj   = HashLookup(GameHashTable(), link);
    WORD cls;
    if (gobj && SafeReadW(gobj + 0x48, &cls)) g_cc.byClass[cls < 32 ? cls : 32]++;
    else g_cc.notGameObj++;
    LinkInfo li = { link, target };
    g_cur[node] = li;
}

struct Churn { DWORD same, targetChanged, linkChanged, added, removed; };
static Churn Compare(const LinkMap& now, const LinkMap& before)
{
    Churn c = { 0, 0, 0, 0, 0 };
    DWORD matched = 0;
    for (LinkMap::const_iterator it = now.begin(); it != now.end(); ++it) {
        LinkMap::const_iterator p = before.find(it->first);
        if (p == before.end()) { c.added++; continue; }
        matched++;
        if (p->second.link != it->second.link) c.linkChanged++;
        else if (p->second.target != it->second.target) c.targetChanged++;
        else c.same++;
    }
    c.removed = (DWORD)before.size() - matched;
    return c;
}

static void WriteCensus(ULONGLONG now)
{
    double secs = (now - g_startTick) / 1000.0;
    Churn f = Compare(g_cur, g_prevFrame);
    char classes[1024] = ""; size_t used = 0;
    for (int i = 0; i <= 32; i++) {
        if (!g_cc.byClass[i]) continue;
        int n = _snprintf_s(classes + used, sizeof(classes) - used, _TRUNCATE, "%s%s=%lu",
                            used ? ";" : "", i < 32 ? CLASS_NAMES[i] : "OutOfRange", g_cc.byClass[i]);
        if (n > 0) used += n;
    }
    if (g_prevCensus.empty()) {
        Log(g_census, "%.1f,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,,,,,,\"%s\"\n",
            secs, g_cc.visits, g_cc.linked, g_cc.flagged, g_cc.idleLeaves, g_cc.idleWithChildren,
            g_cc.notGameObj, g_cc.unreadable,
            f.same, f.targetChanged, f.linkChanged, f.added, f.removed, classes);
    } else {
        Churn l = Compare(g_cur, g_prevCensus);
        Log(g_census, "%.1f,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,\"%s\"\n",
            secs, g_cc.visits, g_cc.linked, g_cc.flagged, g_cc.idleLeaves, g_cc.idleWithChildren,
            g_cc.notGameObj, g_cc.unreadable,
            f.same, f.targetChanged, f.linkChanged, f.added, f.removed,
            l.same, l.targetChanged, l.linkChanged, l.added, l.removed, classes);
    }
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
typedef void (__cdecl *DriverFn)(void);

static void FlushWindow(ULONGLONG now)
{
    if (g_frames == 0) { g_windowStart = now; return; }
    double secs = (now - g_startTick) / 1000.0;
    Log(g_log, "%.1f,%lu,%.3f,%.3f,%.0f,%ld,%.0f,%.0f,%.0f,%lu\n",
        secs, g_frames, g_msSum / g_frames, g_msMax,
        (double)g_visitsSum / g_frames, g_visitsMax,
        (double)g_linkedSum / g_frames, (double)g_flaggedSum / g_frames,
        (double)g_collectedSum / g_frames, g_capHits);
    g_frames = 0; g_msSum = 0; g_msMax = 0;
    g_visitsSum = g_linkedSum = g_flaggedSum = g_collectedSum = 0;
    g_visitsMax = 0; g_capHits = 0;
    g_windowStart = now;
}

static void __cdecl Hook_Driver(void)
{
    ULONGLONG now = GetTickCount64();

    // v1.1: census scheduling (1.0 had no census)
    // Census runs on two consecutive frames every g_censusEvery seconds.
    if (g_countVisits && g_censusEvery > 0) {
        if (g_censusStep == 0 && now - g_lastCensusTick >= (ULONGLONG)g_censusEvery * 1000) g_censusStep = 1;
        else if (g_censusStep == 1) g_censusStep = 2;
    }
    bool census = g_censusStep != 0;
    if (census) { memset(&g_cc, 0, sizeof(g_cc)); g_cur.clear(); g_censusFrame = 1; }

    g_visits = 0; g_linked = 0; g_flagged = 0;
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((DriverFn)g_trampDriver)();               // the original walk, unchanged
    QueryPerformanceCounter(&t1);
    g_censusFrame = 0;

    // v1.1: finish a census frame and skip timing for it
    if (census) {
        if (g_censusStep == 1) {
            g_prevFrame.swap(g_cur);                // first frame: keep as baseline
        } else {
            WriteCensus(now);                       // second frame: compare and write
            g_prevCensus.swap(g_cur);
            g_prevFrame.clear(); g_cur.clear();
            g_censusStep = 0;
            g_lastCensusTick = now;
        }
        return;                                     // census frames are slow: keep them out of timing
    }

    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    LONG collected = *(volatile LONG*)ADDR_COLLECTED;
    g_frames++;
    g_msSum += ms; if (ms > g_msMax) g_msMax = ms;
    g_visitsSum += g_visits; if (g_visits > g_visitsMax) g_visitsMax = g_visits;
    g_linkedSum += g_linked; g_flaggedSum += g_flagged; g_collectedSum += collected;
    if (collected >= 1024) g_capHits++;
    if (now - g_windowStart >= 1000) FlushWindow(now);
}

// Entry of every per-node visit (ECX = node). Counts, optionally records a
// census entry, then continues into the original function.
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
        ; v1.1: on census frames, record this node (registers and flags preserved)
        cmp  dword ptr [g_censusFrame], 0
        je   go_on
        pushfd
        pushad
        push ecx
        call RecordVisit
        add  esp, 4
        popad
        popfd
    go_on:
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
    char ini[MAX_PATH], name[MAX_PATH], path[MAX_PATH];
    PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
    g_countVisits = GetPrivateProfileIntA("X3Perf", "CountVisits", 1, ini);
    // v1.1: new settings CensusEverySeconds and CensusFile
    g_censusEvery = GetPrivateProfileIntA("X3Perf", "CensusEverySeconds", 10, ini);
    GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_log = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CensusFile", "X3Perf-census.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    if (g_countVisits && g_censusEvery > 0) g_census = _fsopen(path, "a", _SH_DENYWR);

    SYSTEMTIME st; GetLocalTime(&st);
    Log(g_log, "# X3Perf 1.1 session %04d-%02d-%02d %02d:%02d:%02d, CountVisits=%d, CensusEverySeconds=%d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, g_countVisits, g_censusEvery);

    if ((DWORD)GetModuleHandleA(NULL) != 0x00400000) { Log(g_log, "# ABORT: game image not at 0x400000\n"); return 0; }
    if (!BytesMatch(ADDR_DRIVER, SIG_DRIVER, sizeof(SIG_DRIVER))) { Log(g_log, "# ABORT: bytes at 0x48FDF0 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }
    if (!BytesMatch(ADDR_VISIT, SIG_VISIT, sizeof(SIG_VISIT)))    { Log(g_log, "# ABORT: bytes at 0x48FB50 differ (wrong X3TC.exe build?) - nothing patched\n"); return 0; }

    QueryPerformanceFrequency(&g_qpf);
    // v1.1: pre-size the census maps
    g_cur.reserve(32768); g_prevFrame.reserve(32768); g_prevCensus.reserve(32768);
    g_trampDriver = MakeTrampoline(ADDR_DRIVER, STEAL_DRIVER);
    g_trampVisit  = MakeTrampoline(ADDR_VISIT, STEAL_VISIT);
    if (!g_trampDriver || !g_trampVisit) { Log(g_log, "# ABORT: could not allocate trampolines\n"); return 0; }

    bool suspended = false;
    for (int tries = 0; tries < 200 && !suspended; tries++) {
        suspended = SuspendOthersSafely();
        if (!suspended) Sleep(5);
    }
    if (!suspended) { Log(g_log, "# ABORT: could not find a safe moment to patch\n"); return 0; }

    g_startTick = g_windowStart = GetTickCount64();
    // v1.1: first census about 3 s after the hooks go in
    g_lastCensusTick = g_startTick - (ULONGLONG)g_censusEvery * 1000 + 3000;   // first census ~3 s in
    bool ok = WriteJump(ADDR_DRIVER, STEAL_DRIVER, (DWORD)&Hook_Driver);
    if (ok && g_countVisits) ok = WriteJump(ADDR_VISIT, STEAL_VISIT, (DWORD)&Hook_Visit);
    ResumeAll();

    if (!ok) { Log(g_log, "# ERROR: patch write failed\n"); return 0; }
    Log(g_log, "# hooks installed: driver=yes visit=%s\n", g_countVisits ? "yes" : "no");
    Log(g_log, "seconds,frames,walk_ms_avg,walk_ms_max,visits_avg,visits_max,linked_avg,flagged_avg,collected_avg,frames_at_1024_cap\n");
    // v1.1: census log header
    if (g_census) {
        Log(g_census, "# X3Perf 1.1 census session %04d-%02d-%02d %02d:%02d:%02d\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        Log(g_census, "seconds,visits,linked,flagged,idle_leaves,idle_with_children,linked_not_game_object,unreadable,"
                      "frame_same,frame_target_changed,frame_link_changed,frame_added,frame_removed,"
                      "since_last_same,since_last_target_changed,since_last_link_changed,since_last_added,since_last_removed,"
                      "linked_by_game_class\n");
    }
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
