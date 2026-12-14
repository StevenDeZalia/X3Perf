#if !defined(_M_IX86)
#error X3Perf must be built as 32-bit x86 (use the "x86 Native Tools Command Prompt").
#endif
#define WIN32_LEAN_AND_MEAN
// ===========================================================================================
// X3Perf.dll - performance patches for X3: Terran Conflict 3.4 (Steam), loaded into the running
// game by X3PerfInject.exe. Nothing on disk is changed.
//
// HOW TO READ THIS FILE
//   Every feature follows the same pattern:
//     1. A signature check: the exact bytes at the game address must match (BytesMatch), or the
//        feature is not installed. All addresses are for X3TC.exe 3.4 at base 0x00400000.
//     2. A redirect: a call target, a jump or an import slot is pointed at code in this file.
//     3. A fast path with a switch back to the game's own code (hotkey and X3Perf.ini), plus
//        Shadow / Compare / Check modes that run both and count disagreements.
//     4. A safety net at runtime (periodic checked walks, shadow passes, SEH around every read of
//        game memory). Any failure returns the feature to the game's code for the session.
//   All patched code runs on the game's main thread. Extra threads: install, speech, beep,
//   profiler sampler (Profile=1) and the writer-trace helper (WriterTrace=1).
//
// SECTION MAP (in file order)
//   Target addresses, state ............. ADDR_DRIVER / SIG_VISIT, g_* walk state, Log
//   Calling into the game ............... RD, IsActive, VisitSelf, CallSelf, CallOriginal
//   Relevant set and filters ............ RelLookup / RelInsert / FiltMaybe / RelAddActive
//   Pending "seen" check ................ PseenBuild / PseenVisit / PseenWasSeen
//   Walker (REPLACEMENT / COMPARE) ...... Walk, WalkLoop, WalkResume, StackCheck
//   Keyframe search hints ............... KeySearchC, KeyStub0-2, PrefetchKeys
//   Millisecond loop, transform timing .. Hook_MsInc, Hook_Tf0 / Hook_Tf1
//   Cached walk ......................... CachedRoot, TopLevelVisit, Hook_Visit
//   Idle-root skip ...................... LooseLoopC / Hook_Loose, SceneLoopC / Hook_Scenes
//   Rotation maths ...................... DetectCpu, ResolvePath, MathDispatch, Hook_Slerp
//   Speech .............................. SpeechThread, Announce
//   Change hooks (cache invalidation) ... CHG table, ChgStub*, ChgCheck, StartPost, SortPre/Post
//   Pending set, new nodes .............. PendAdd / PendPrune, NewNodeRecord, Hook_NewA/B/X
//   Census and cache checks ............. ProjectPass, SimulateCached, CensusCheck, DumpHooks
//   Writer trace (debug registers) ...... WriterVeh, DbgThread, ArmWatch, WatchSwap
//   Sampling profiler ................... ProfThread, ProfAdd, ProfDump
//   Frame timing ........................ Hook_Present, CpuNow, FlushWindow
//   Collision pass ...................... CountColObjects, SnapTake, ArrTake, SkipFrom,
//                                         PredictPairI, OrderCheck, ColPairShadow,
//                                         Hook_PairStart, Hook_GenPass, Hook_Collide
//   Shot counter ........................ ShotWalk, ShotPass, ShotTick
//   D3DX counters, export map ........... PrepareD3DXCounters, WriteExportMap
//   Controller check .................... Hook_XInputGetState, XinCheck, XinPatch
//   Hotkeys and per-frame driver ........ PollHotkey, Hook_Driver
//   Patching helpers .................... BytesMatch, MakeTrampoline, WriteJump, SuspendOthersSafely
//   Setup ............................... InstallThread, DllMain
//
// MORE
//   ARCHITECTURE.md (components, addresses, safety checks), USAGE.md (settings, hotkeys, logs),
//   CHANGELOG.md (what changed in each version and what testing showed; the long version history
//   that used to open this file lives there now, and in the sealed 1.18.3 folder).
//   Development standards: STYLE_GUIDE.md.
//
// Version 1.19 (stage 1 of the style pass): comments only. The compiled code is meant to be
// identical to 1.18.3, so runtime strings (log headers, the spoken "ready" line) still say 1.18.3.
// ===========================================================================================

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
#include "Slerp.h"
#include <sapi.h>         // v1.5: Windows speech
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "sapi.lib")    // v1.5: CLSID_SpVoice / IID_ISpVoice
#pragma comment(lib, "user32.lib")   // v1.2 build fix: GetAsyncKeyState (hotkey)
#pragma comment(lib, "winmm.lib")    // v1.8: timeBeginPeriod (1 ms sleep resolution for the sampler)
#include <mmsystem.h>
#include <algorithm>
// v1.2: C4733 warns that VisitSelf writes FS:[0]. That is intended: it rebuilds the
// game's own SEH frame, and the handler (0x5304D0) lives in X3TC.exe, which is what
// Windows checks it against, not this DLL.
#pragma warning(disable: 4733)

// ---------------------------------------------------------------------------
// Target addresses and expected bytes (X3TC.exe 3.4, fixed base 0x400000)
// ---------------------------------------------------------------------------
static const DWORD ADDR_DRIVER    = 0x0048FDF0;
static const DWORD ADDR_VISIT     = 0x0048FB50;
static const DWORD ADDR_SELFWORK  = 0x0048FB84;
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
enum { MODE_ORIGINAL = 0, MODE_COMPARE = 1, MODE_REPLACEMENT = 2, MODE_CACHED = 3 };   // v1.7.5: CACHED
static const char* MODE_NAMES[] = { "ORIGINAL", "COMPARE", "REPLACEMENT", "CACHED" };

// ---------------------------------------------------------------------------
// State (game main thread only, except during installation)
// ---------------------------------------------------------------------------
static HMODULE g_self;
static FILE*   g_log;
static FILE*   g_cmpLog;
static int     g_mode = MODE_ORIGINAL;   // v1.2: requested mode
static int     g_frameMode;              // v1.2: mode used for the current frame
static int     g_allowReplacement;
static int     g_maxMismatchDetails = 50;

static DWORD g_trampDriver;
static DWORD g_trampVisit;
static bool  g_hasSSE;                    // v1.4: set by DetectCpu() before any hook runs

static volatile LONG g_inWalk;           // v1.2: 1 while a top-level visit is running
static volatile LONG g_recording;        // v1.2: COMPARE: record nested visits
static volatile LONG g_visits;
static LONG  g_active;
static unsigned __int64 g_selfTicks;     // v1.3.1: TSC ticks spent in per-node work this frame
static double g_tscPerMs;                // v1.3.1: TSC calibration
static unsigned __int64 g_selfTicksSum;  // v1.3.1: per-second accumulator
static HWND  g_gameWnd;
static char  g_baseTitle[256];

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

// Writes one formatted line to a log file and flushes it at once (so a crash loses nothing).
// A NULL file (log not opened) is ignored.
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

// True if scene node n does animation work this frame: it has a cut (+0x258) and is not
// paused (flag 0x200 in +0x1F4), or it is forced active (flag 0x1000). Same test as the game's.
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

// Runs the game's own per-node work for one node (no children): VisitSelf with ECX = node.
__declspec(noinline) static void CallSelf(DWORD node)
{
    __asm {
        mov  ecx, node
        call VisitSelf
    }
}

// Runs the game's complete original visit (node and its whole subtree) via the trampoline.
// Used for subtrees deeper than our stack and in ORIGINAL / COMPARE modes.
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

// v1.6: census state (game main thread only)
static int   g_census = 1;                // ini Census
static bool  g_censusOn;                  // census runs this frame (REPLACEMENT only)
static bool  g_frameFallback;             // a depth fallback happened: frame not comparable
static std::vector<DWORD> g_actual;       // nodes that did work this frame, in visit order
static std::vector<DWORD> g_cache;        // simulated cached list
static bool  g_cacheValid;
static FILE* g_cacheLog;                  // v1.7: declared here (used by StackCheck)
// v1.7.5: per-root cache and the cached walk
struct RootRec { DWORD root, b, e; bool rel; bool loose; BYTE list; DWORD scene; };   // v1.9.8 loose; v1.9.9 list (1 loose, 2 scene+8, 3 scene+0x1C) and scene
static volatile LONG g_inLoose;            // v1.9.8: the driver's loose-list loop is running (our C loop)
static volatile LONG g_rootList;           // v1.9.9: list of the root being visited (0 unknown, 1 loose, 2 scene+8, 3 scene+0x1C)
static volatile DWORD g_rootScene;         // v1.9.9: its scene
static std::vector<RootRec> g_frameRoots;  // full frame: every root with work or relevant at cache time
static std::vector<RootRec> g_croots;      // cache: roots with cached nodes, ranges into g_cache
struct KeyHint {                            // v1.9 / v1.9.1: 64 bytes, one per cached node
    const int* rec;                        // v1.9.1: ScenePose path record (0x58 bytes)
    const int* arr[3]; int idx[3];         // key array and last index, channels 0-2
    const char* last[6];                   // v1.9.1: last key of each of the 6 channels
    int pad[3];
};
static std::vector<KeyHint> g_hints;       // v1.9: parallel to g_cache
static bool  g_diagOn;                     // parent / stack diagnostics (CACHE-COMPARE only)
static bool  g_frameCached;                // this frame uses the cache
static bool  g_cfFallback;                 // cached frame switched to full walking
static size_t g_cRootIdx;                  // next expected cached root
static int   g_allowCache, g_safetyEvery = 120;
static bool  g_cacheBroken;                // safety check failed: cache off for the session
static DWORD g_cfFrames, g_cfRootFallbacks, g_cfResumes, g_cfChainFails, g_safetyChecks, g_safetyFails;
static ULONGLONG g_totCf, g_totCfFallbacks, g_totCfResumes, g_totSafety, g_totSafetyFails;
static double g_cfMsSum, g_fullMsSum; static DWORD g_fullFrames;
static volatile LONG g_forceDirty;
static bool  g_safetyPending;              // safety frame was dirty: check on the next clean full frame
static DWORD g_curRoot;                   // v1.7: root of the current top-level visit
static volatile LONG g_walkDirtyNew;      // v1.7: a hook said "dirty" while the walk ran
static long  g_resumeIdx = -1;            // v1.7: actual-list index where a cached walk would resume
static LONG  g_stackSampleAt;             // v1.7: also check the stack at this active-node count
static DWORD g_cenStackChecks, g_cenStackMismatches;   // v1.7 (per log window)
static ULONGLONG g_totStackChecks, g_totStackMismatches;
static int   g_stackDetails;

// --- v1.7.1: "relevant" set = cached nodes (flag 1) and their ancestors (flag 2), built
// during every full walk from the walker's own stack (exact ancestors in walk order) into
// a second table, swapped in when the cache is rebuilt from that walk. ---
#define REL_BITS 18
#define REL_SIZE (1u << REL_BITS)
struct RelTable { DWORD key[REL_SIZE]; DWORD gen[REL_SIZE]; BYTE flag[REL_SIZE]; DWORD curGen, count; bool valid; };
static RelTable g_relA, g_relB;
static RelTable* g_rel = &g_relA;          // used by the hooks (matches g_cache)
static RelTable* g_relBuild = &g_relB;     // being built by this frame's walk
static bool  g_relValid;
static DWORD g_relOverflows;
static inline DWORD RelHash(DWORD k) { return ((k >> 3) * 2654435761u) >> (32 - REL_BITS); }
// Relevant-set lookup (open addressing, generation-tagged so clearing is O(1)).
// Returns the node's flags: 1 = cached node, 2 = ancestor of a cached node, 0 = not relevant.
static BYTE RelLookup(DWORD k)
{
    RelTable* t = g_rel;
    DWORD h = RelHash(k);
    for (;;) {
        if (t->gen[h] != t->curGen) return 0;
        if (t->key[h] == k) return t->flag[h];
        h = (h + 1) & (REL_SIZE - 1);
    }
}
// Inserts key k with flags f into relevant table t (flags are OR-ed if present).
static bool RelInsert(RelTable* t, DWORD k, BYTE f)     // true if new
{
    DWORD h = RelHash(k);
    for (;;) {
        if (t->gen[h] != t->curGen) { t->gen[h] = t->curGen; t->key[h] = k; t->flag[h] = f; t->count++; return true; }
        if (t->key[h] == k) { t->flag[h] |= f; return false; }
        h = (h + 1) & (REL_SIZE - 1);
    }
}
// v1.8.1: bit filter over the relevant set (one bit per key, 2^20 bits = 128 KB, fits the L2
// cache). Bit clear = key certainly not in the set; bit set = maybe, do the real lookup.
// Double-buffered and swapped together with g_rel / g_relBuild.
#define FILT_BITS 20
#define FILT_WORDS (1u << (FILT_BITS - 5))
static DWORD g_filtA[FILT_WORDS], g_filtB[FILT_WORDS];
static DWORD* g_filt = g_filtA;            // matches g_rel
static DWORD* g_filtBuild = g_filtB;       // matches g_relBuild
static ULONGLONG g_totFiltSkip, g_totFiltPass, g_totFiltFalse, g_totRootDirect;   // v1.8.1 counters
static inline DWORD FiltHash(DWORD k) { return ((k >> 3) * 0x85EBCA6Bu) >> (32 - FILT_BITS); }
static inline void FiltSet(DWORD* f, DWORD k) { DWORD h = FiltHash(k); f[h >> 5] |= 1u << (h & 31); }
static inline bool FiltMaybe(DWORD k) { DWORD h = FiltHash(k); return ((g_filt[h >> 5] >> (h & 31)) & 1) != 0; }
// Starts building the next relevant set and filter (double-buffered; swapped in by RebuildCache).
static void RelStartBuild(void)
{
    g_relBuild->curGen++; g_relBuild->count = 0; g_relBuild->valid = true;
    memset(g_filtBuild, 0, sizeof(g_filtA));
}
// Called by the walker for an active node n whose frame is g_stack[sp-1]: n and every node
// below it on the stack (its ancestors) become relevant.
static void RelAddActive(DWORD n, int sp)
{
    RelTable* t = g_relBuild;
    if (!t->valid) return;
    RelInsert(t, n, 1); FiltSet(g_filtBuild, n);                       // v1.8.1: filter too
    for (int j = sp - 2; j >= 0; j--) {
        if (!RelInsert(t, g_stack[j].node, 2)) break;   // already there: so are its ancestors
        FiltSet(g_filtBuild, g_stack[j].node);
    }
    if (t->count > REL_SIZE / 2) { t->valid = false; g_relOverflows++; }
}
// v1.7.3: "tree" set = every node the last full walk visited (double-buffered like above)
static RelTable g_treeA, g_treeB;
static RelTable* g_tree = &g_treeA;  static RelTable* g_treeBuild = &g_treeB;
static bool g_treeValid;
// Tree set (1.7.3): was node k visited by the last full walk? Used by PendMode 0 / 2 only.
static BYTE TreeLookup(DWORD k)
{
    RelTable* t = g_tree;
    DWORD h = RelHash(k);
    for (;;) {
        if (t->gen[h] != t->curGen) return 0;
        if (t->key[h] == k) return 1;
        h = (h + 1) & (REL_SIZE - 1);
    }
}
// Adds a visited node to the tree set being built (gives up, marking it invalid, if over half full).
static inline void TreeAdd(DWORD n)
{
    RelTable* t = g_treeBuild;
    if (!t->valid) return;
    RelInsert(t, n, 1);
    if (t->count > REL_SIZE / 2) t->valid = false;
}
static void TreeSwap(void) { RelTable* t = g_tree; g_tree = g_treeBuild; g_treeBuild = t; g_treeValid = g_tree->valid; }
static void InvalidateCache(void) { g_cacheValid = false; g_relValid = false; }
static void PendPrune(void);

// v1.12: pending-node "seen in this walk" check (replaces the per-node tree set in PendMode 1/2)
static int   g_pendMode = 1;                    // 0 old tree set, 1 new, 2 check (old decides)
static int   g_pendModeFrame = 1;               // mode used by the current full walk
#define PSEEN_FILT_BITS 16
static DWORD g_pseenFilt[1u << (PSEEN_FILT_BITS - 5)];
static std::vector<DWORD> g_pseenKey;           // open addressing, power of two, 0 = empty
static std::vector<BYTE>  g_pseenSeen;
static DWORD g_pseenMask;
static bool  g_pseenOn;                         // built for this walk
static DWORD g_pendPrunedWin, g_pendUnsafeWin, g_pendExtraWin, g_pendCountLast;
static ULONGLONG g_totPendUnsafe, g_totPendExtra, g_totPendPruned;
static inline DWORD PseenHash(DWORD k) { return (k >> 3) * 2654435761u; }
static inline DWORD PseenFiltHash(DWORD k) { return ((k >> 3) * 0x85EBCA6Bu) >> (32 - PSEEN_FILT_BITS); }
// Builds the per-walk "seen" table for the pending nodes (PendMode 1): a small hash table plus
// an 8 KB bit filter, so each node the walk visits costs one bit test (PseenVisit).
static void PseenBuild(const std::vector<DWORD>& list)
{
    memset(g_pseenFilt, 0, sizeof(g_pseenFilt));
    DWORD cap = 64; while (cap < list.size() * 2 + 2) cap <<= 1;
    g_pseenKey.assign(cap, 0); g_pseenSeen.assign(cap, 0); g_pseenMask = cap - 1;
    for (size_t i = 0; i < list.size(); i++) {
        DWORD k = list[i]; if (!k) continue;
        DWORD h = PseenHash(k) & g_pseenMask;
        while (g_pseenKey[h] && g_pseenKey[h] != k) h = (h + 1) & g_pseenMask;
        g_pseenKey[h] = k;
        DWORD f = PseenFiltHash(k); g_pseenFilt[f >> 5] |= 1u << (f & 31);
    }
    g_pseenOn = true;
}
static inline void PseenVisit(DWORD n)          // every visited node: one bit test
{
    DWORD f = PseenFiltHash(n);
    if (!((g_pseenFilt[f >> 5] >> (f & 31)) & 1)) return;
    DWORD h = PseenHash(n) & g_pseenMask;
    for (;;) {
        DWORD k = g_pseenKey[h];
        if (!k) return;
        if (k == n) { g_pseenSeen[h] = 1; return; }
        h = (h + 1) & g_pseenMask;
    }
}
static bool PseenWasSeen(DWORD n)               // false = not seen or unknown (keep)
{
    if (!g_pseenOn || g_pseenKey.empty()) return false;
    DWORD h = PseenHash(n) & g_pseenMask;
    for (;;) {
        DWORD k = g_pseenKey[h];
        if (!k) return false;
        if (k == n) return g_pseenSeen[h] != 0;
        h = (h + 1) & g_pseenMask;
    }
}
// Makes the nodes that did work in this full walk the new cache: per-root ranges (g_croots),
// node list (g_cache), hint slots, and swaps in the relevant set / filter built by the same walk.
// Then prunes the pending set. Called only after a clean, fully checked full walk.
static void RebuildCache(void)
{
    g_croots.clear();
    for (size_t i = 0; i < g_frameRoots.size(); i++)
        if (g_frameRoots[i].e > g_frameRoots[i].b) g_croots.push_back(g_frameRoots[i]);
    g_cache.swap(g_actual); g_cacheValid = true;
    if (g_hints.size() < g_cache.size()) g_hints.resize(g_cache.size() + 1024);   // v1.9 (old slots: checked before use)
    RelTable* t = g_rel; g_rel = g_relBuild; g_relBuild = t;
    DWORD* f = g_filt; g_filt = g_filtBuild; g_filtBuild = f;
    g_relValid = g_rel->valid;
    PendPrune();
}

// v1.7.1: parent pointer check (R6) for every active node
static DWORD g_cenParentMismatches; static ULONGLONG g_totParentMismatches; static int g_parentDetails;

// v1.7: the walker has just finished node n's own work and popped it (sp = frames left).
// A cached walk resuming here would rebuild the stack from n's parent chain (+0x18) up to
// the current root, each level pointing at the next child to visit. Check that this equals
// the real walker's stack.
static DWORD g_chain[MAX_DEPTH];
static void StackCheck(DWORD n, int sp, const char* why)
{
    g_cenStackChecks++; g_totStackChecks++;
    int k = 0; DWORD x = n; bool ok = true;
    while (x != g_curRoot) {
        DWORD p = RD(x + 0x18);
        if (!p || k >= MAX_DEPTH) { ok = false; break; }
        g_chain[k++] = p; x = p;
    }
    bool chainOk = ok;
    if (ok && k != sp) ok = false;
    for (int j = 0; ok && j < sp; j++) {
        DWORD en = g_chain[k - 1 - j];
        DWORD ec = (j == sp - 1) ? RD(n) : g_chain[k - 2 - j];
        if (g_stack[j].node != en || g_stack[j].child != ec) ok = false;
    }
    if (!ok) {
        g_cenStackMismatches++; g_totStackMismatches++;
        if (g_stackDetails < 50) {
            g_stackDetails++;
            Log(g_cacheLog, "STACK-MISMATCH (%s) frame %lu: node %08lX root %08lX real depth %d, parent chain %s, chain length %d\n",
                why, g_frameNo, n, g_curRoot, sp, chainOk ? "reached the root" : "did NOT reach the root", k);
        }
    }
}

// Prefetches the three lines of a node the walker reads first: links, flags (+0x1F4), cut (+0x258).
static inline void Prefetch3(DWORD n)
{
    if (!n) return;
    _mm_prefetch((const char*)n, _MM_HINT_T0);
    _mm_prefetch((const char*)(n + 0x1F4), _MM_HINT_T0);
    _mm_prefetch((const char*)(n + 0x258), _MM_HINT_T0);
}

static void WalkLoop(int sp, bool dry);
// Full walk of one root's subtree in the game's exact order (iterative version of 0x48FB50).
// dry = true (COMPARE): only records which nodes would do work, calls nothing in the game.
static void Walk(DWORD root, bool dry)
{
    g_stack[0].node = root;
    g_stack[0].child = RD(root + 0x0C);
    if (dry) { g_dryVisits++; if (IsActive(root)) g_dry.push_back(root); }
    else { g_visits++; if (g_censusOn) { if (g_pendModeFrame != 1) TreeAdd(root); if (g_pseenOn) PseenVisit(root); } }   // v1.7.3; v1.12
    WalkLoop(1, dry);
}

// v1.7.5: the walker loop, also used to resume after a cached node (stack prepared by caller)
static void WalkLoop(int sp, bool dry)
{
    while (sp > 0) {
        Frame* f = &g_stack[sp - 1];
        DWORD c = f->child;
        DWORD cnext = c ? RD(c) : 0;
        if (cnext != 0) {                         // c is a real child (not the sentinel)
            if (sp >= MAX_DEPTH) {                // too deep: hand this subtree to the original code
                if (dry) { g_dryAborted = true; return; }
                g_fallbacks++;
                g_frameFallback = true;           // v1.6: subtree not recorded by the census
                CallOriginal(c);                  // g_inWalk is set, so nested visits go straight to the original
                f->child = RD(c);
                continue;
            }
            if (g_hasSSE) Prefetch3(cnext);       // v1.4: prefetch is an SSE instruction: only if supported
            g_stack[sp].node = c;
            g_stack[sp].child = RD(c + 0x0C);
            sp++;
            if (dry) { g_dryVisits++; if (IsActive(c)) g_dry.push_back(c); }
            else { g_visits++; if (g_censusOn) { if (g_pendModeFrame != 1) TreeAdd(c); if (g_pseenOn) PseenVisit(c); } }   // v1.7.3; v1.12
        } else {                                  // all children done: this node's own work
            DWORD n = f->node;
            bool did = false;
            if (!dry && IsActive(n)) {
                g_active++;
                if (g_censusOn) {
                    g_actual.push_back(n);                // v1.6: active at the moment of its own work
                    RelAddActive(n, sp);
                    if (g_diagOn) {                       // v1.7.5: diagnostics only in CACHE-COMPARE
                        DWORD wp = sp >= 2 ? g_stack[sp - 2].node : 0;   // v1.7.1: parent as the walk sees it
                        DWORD pp = RD(n + 0x18);
                        if (pp != wp) {
                            g_cenParentMismatches++; g_totParentMismatches++;
                            if (g_parentDetails < 50) {
                                g_parentDetails++;
                                Log(g_cacheLog, "PARENT-MISMATCH frame %lu: node %08lX +18 %08lX walk parent %08lX depth %d root %08lX owner %08lX\n",
                                    g_frameNo, n, pp, wp, sp - 1, g_curRoot, RD(n + 0x1C));
                            }
                        }
                    }
                }
                unsigned __int64 t0 = __rdtsc();      // v1.3.1: time the game's per-node work
                CallSelf(n);
                g_selfTicks += __rdtsc() - t0;
                did = true;
            }
            sp--;
            if (sp > 0) {
                Frame* p = &g_stack[sp - 1];
                p->child = RD(p->child);          // next sibling, read after the subtree finished
            }
            if (did && g_censusOn) {                          // v1.7: resume point / sampled check
                if (g_walkDirtyNew && g_resumeIdx < 0) {
                    g_resumeIdx = (long)g_actual.size();
                    if (g_diagOn) StackCheck(n, sp, "resume");
                } else if (g_diagOn && g_stackSampleAt && (g_active % g_stackSampleAt) == 0) {   // v1.7.1: every 1000th
                    StackCheck(n, sp, "sample");
                }
            }
        }
    }
}

// v1.7.5: resume a full walk right after cached node n's own work, inside root `root`.
// The stack is rebuilt from n's parent chain (+0x18), as validated by StackCheck.
static bool WalkResume(DWORD n, DWORD root)
{
    int k = 0; DWORD x = n;
    while (x != root) {
        DWORD p = RD(x + 0x18);
        if (!p || k >= MAX_DEPTH) return false;
        g_chain[k++] = p; x = p;
    }
    for (int j = 0; j < k; j++) {
        g_stack[j].node  = g_chain[k - 1 - j];
        g_stack[j].child = (j == k - 1) ? RD(n) : g_chain[k - 2 - j];
    }
    WalkLoop(k, false);
    return true;
}

// v1.7.6: the cache lines of a node that the per-node work and the pose code use (Ghidra).
static DWORD g_pfDist = 6;                 // v1.9.7: prefetch distance in nodes (1.7.6-1.9.6: 6)
static inline void PrefetchNode(DWORD n)
{
    const char* p = (const char*)n;
    _mm_prefetch(p + 0x000, _MM_HINT_T0);
    _mm_prefetch(p + 0x040, _MM_HINT_T0);
    _mm_prefetch(p + 0x100, _MM_HINT_T0);
    _mm_prefetch(p + 0x140, _MM_HINT_T0);
    _mm_prefetch(p + 0x1C0, _MM_HINT_T0);
    _mm_prefetch(p + 0x200, _MM_HINT_T0);
    _mm_prefetch(p + 0x240, _MM_HINT_T0);
}

// v1.9.1: prefetch the key data a node's pose code will read (addresses from its hint slot)
struct KeyHint;
static inline void PrefetchKeys(const KeyHint* h);
// v1.7.5: one root of a cached frame. Returns false if this root must be walked in full.
// ---------------------------------------------------------------------------
// v1.9: keyframe search hints
// ---------------------------------------------------------------------------
static const DWORD ADDR_KEYSEARCH = 0x00497390;
static const DWORD KEY_SITES[3] = { 0x0048E5D4, 0x0048E798, 0x0048E9A0 };   // call 0x497390
static const BYTE SIG_KEYSEARCH[] = { 0x83,0xC1,0xFF,0x53,0x8B,0x5C,0x24,0x08,0x8D,0x04,0x89,0x56,0xC1,0xE0,0x04,0x33,0xF6 };
static KeyHint* g_hintCur;                 // slot of the node being worked on (cached frames only)
static bool  g_keyOk;                      // call sites redirected
static int   g_keyFast = 1;                // v1.9.1: 1 = Fast (slots, hint and/or prefetch), 0 = game's search only
static int   g_keyHint = 1;                // use the hint index (when Fast)
static int   g_keyPrefetch = 1;            // v1.9.1: prefetch key data ahead (when Fast)
static int   g_keyCompare;                 // 1 = run both, count differences, return the game's
static DWORD g_ksCalls, g_ksNoSlot, g_ksHitSame, g_ksHitNext, g_ksMiss, g_ksCmp, g_ksCmpBad;   // per window
static ULONGLONG g_totKsCalls, g_totKsHit, g_totKsMiss, g_totKsCmp, g_totKsCmpBad;
static int   g_ksDetails;

// The game's own search, called exactly as the game calls it (ECX = count, EDI = time, array on stack).
__declspec(naked) static int __cdecl OrigKeySearch(int /*n*/, const int* /*keys*/, int /*t*/)
{
    __asm {
        push edi
        mov  ecx, [esp + 8]
        mov  eax, [esp + 12]
        mov  edi, [esp + 16]
        push eax
        mov  eax, ADDR_KEYSEARCH
        call eax
        add  esp, 4
        pop  edi
        ret
    }
}
#define KT(a, i) ((a)[(i) * 20])           // key i's time (keys are 0x50 bytes)
// Accept index i only if it is the answer by definition (see header). Under non-decreasing key
// times this is the index the binary search returns.
static inline bool KeyFits(const int* a, int n, int i, int t)
{
    if (i < 0 || i > n - 1) return false;
    if (i == n - 1) return t >= KT(a, i);
    return KT(a, i) < t && t < KT(a, i + 1);
}
// v1.9.1: record the path record and the last-key addresses FUN_0048D760 reads
static void SlotRecord(KeyHint* h, const int* rec)
{
    h->rec = rec;
    h->last[0] = rec[0] ? (const char*)rec[1] + rec[0] * 0x50 - 0x50 : 0;
    h->last[1] = rec[2] ? (const char*)rec[3] + rec[2] * 0x50 - 0x50 : 0;
    h->last[2] = rec[4] ? (const char*)rec[5] + rec[4] * 0x50 - 0x50 : 0;
    h->last[3] = rec[6] ? (const char*)rec[7] + rec[6] * 0x0C - 0x0C : 0;
    h->last[4] = rec[8] ? (const char*)rec[9] + rec[8] * 0x14 - 0x14 : 0;
    h->last[5] = rec[10] ? (const char*)rec[11] + rec[10] * 0x0C - 0x0C : 0;
}
// Replacement for the game's binary key search (0x497390) at the three ScenePose call sites.
// Tries last frame's index i, then i+1, accepting one only if KeyFits proves it is the answer;
// otherwise runs the game's search. In KeyCompare mode both run and the game's answer wins.
// n = key count, a = key array, t = time, ch = channel 0-2, rec = ScenePose path record.
static int __cdecl KeySearchC(int n, const int* a, int t, int ch, const int* rec)
{
    g_ksCalls++;
    KeyHint* h = g_hintCur;
    if (!h || !g_keyFast) { g_ksNoSlot++; return OrigKeySearch(n, a, t); }
    if (h->rec != rec) SlotRecord(h, rec);
    int r = -1;
    if (g_keyHint && h->arr[ch] == a) {
        int i = h->idx[ch];
        if (KeyFits(a, n, i, t)) { r = i; g_ksHitSame++; }
        else if (KeyFits(a, n, i + 1, t)) { r = i + 1; g_ksHitNext++; }
    }
    if (r < 0) { g_ksMiss++; r = OrigKeySearch(n, a, t); }
    else if (g_keyCompare) {
        int o = OrigKeySearch(n, a, t);
        g_ksCmp++;
        if (o != r) {
            g_ksCmpBad++;
            if (g_ksDetails < 100) {
                g_ksDetails++;
                Log(g_cacheLog, "KEY-MISMATCH frame %lu channel %d keys %08lX n %d t %d: hint %d, game %d\n",
                    g_frameNo, ch, (DWORD)a, n, t, r, o);
            }
            r = o;                                                  // the game's answer wins
        }
    }
    h->arr[ch] = a; h->idx[ch] = r;
    return r;
}
// At all three call sites EAX holds ScenePose's path record (v1.9.1: passed on as 'rec').
#define KEY_STUB(CH) __declspec(naked) static void KeyStub##CH(void) { __asm { \
    __asm mov edx, [esp + 4] \
    __asm push eax \
    __asm push CH \
    __asm push edi \
    __asm push edx \
    __asm push ecx \
    __asm call KeySearchC \
    __asm add esp, 20 \
    __asm ret } }
KEY_STUB(0)
KEY_STUB(1)
KEY_STUB(2)
static void* const KEY_STUBS[3] = { (void*)&KeyStub0, (void*)&KeyStub1, (void*)&KeyStub2 };

// v1.9.4: millisecond event loop increment (see header)
static const DWORD ADDR_MSINC = 0x0048FD45;
static const int   STEAL_MSINC = 13;
static const BYTE  SIG_MSINC[13] = { 0x83,0xC3,0x01, 0x3B,0x5C,0x24,0x10, 0x0F,0x8C,0x0E,0xFF,0xFF,0xFF };
static DWORD g_msLoopTop = 0x0048FC60, g_msLoopExit = 0x0048FD52;
static bool  g_msOk;
static int   g_msFast = 1;
static DWORD g_msSteps, g_msSkipped;      // per window: increments taken, milliseconds skipped
static ULONGLONG g_totMsSteps, g_totMsSkipped;

// v1.9.5: timestamps around the transform pass (see header)
static const DWORD ADDR_TF0 = 0x004729B9, ADDR_TF1 = 0x004729EC;
static const BYTE  SIG_TF0[5] = { 0xA1,0x4C,0x46,0x60,0x00 };      // mov eax,[0x60464C]
static const BYTE  SIG_TF1[5] = { 0x8B,0x50,0x18,0x39,0x1A };      // mov edx,[eax+18h] / cmp [edx],ebx
static DWORD g_tfBack0 = 0x004729BE, g_tfBack1 = 0x004729F1;
static bool  g_tfOk;
static DWORD g_tfT0Lo, g_tfT0Hi, g_tfSumLo, g_tfSumHi, g_tfCalls;
// HOOK CONTRACT  0x4729B9 (start of the transform pass), entered by a 5-byte jmp.
//   Saves the TSC in g_tfT0; preserves EAX / EDX; re-executes the displaced
//   "mov eax,[0x60464C]" and jumps back to 0x4729BE. Signature: SIG_TF0.
__declspec(naked) static void Hook_Tf0(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        mov  g_tfT0Lo, eax
        mov  g_tfT0Hi, edx
        pop  eax
        pop  edx
        mov  eax, dword ptr ds:[0x0060464C]   // displaced instruction
        jmp  dword ptr [g_tfBack0]
    }
}
// HOOK CONTRACT  0x4729EC (end of the transform pass), entered by a 5-byte jmp.
//   Adds the elapsed TSC to g_tfSum; preserves EAX / EDX; re-executes "mov edx,[eax+18h] /
//   cmp [edx],ebx" and jumps to 0x4729F1 with the flags of that cmp intact. Signature: SIG_TF1.
__declspec(naked) static void Hook_Tf1(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        sub  eax, g_tfT0Lo
        sbb  edx, g_tfT0Hi
        add  g_tfSumLo, eax
        adc  g_tfSumHi, edx
        inc  g_tfCalls
        pop  eax
        pop  edx
        mov  edx, [eax + 0x18]                 // displaced instructions
        cmp  [edx], ebx
        jmp  dword ptr [g_tfBack1]             // flags of the cmp go to the je at 0x4729F1
    }
}
// HOOK CONTRACT  0x48FD45 (13-byte increment of the per-millisecond event loop), entered by a jmp.
//   In: EBX = current millisecond i, [esp+10h] = loop end (the game's own frame layout).
//   Fast: steps EBX straight to the next j with j % 33 == 1 (the only ms where the game acts) and
//   jumps to the loop top 0x48FC60, or to the exit 0x48FD52 at the end. Original: i + 1, same exits.
//   Uses EAX / EDX (dead at this point in the game's code); ECX preserved. Signature: SIG_MSINC.
__declspec(naked) static void Hook_MsInc(void)
{
    __asm {
        cmp  g_msFast, 0
        je   orig
        lea  eax, [ebx + 1]                 // j = i + 1
        cmp  eax, 1
        jg   calc
        mov  eax, 1                         // no i <= 0 has i % 33 == 1: next is 1
        jmp  have
    calc:
        push ecx
        push eax
        dec  eax                            // j - 1 > 0
        xor  edx, edx
        mov  ecx, 33
        div  ecx                            // edx = (j - 1) % 33
        pop  eax
        pop  ecx
        test edx, edx
        jz   have
        add  eax, 33
        sub  eax, edx                       // next j with j % 33 == 1
    have:
        mov  edx, eax
        sub  edx, ebx
        dec  edx
        add  g_msSkipped, edx
        inc  g_msSteps
        cmp  eax, [esp + 0x10]              // the loop's end, read as the game reads it
        jge  done
        mov  ebx, eax
        jmp  dword ptr [g_msLoopTop]
    done:
        jmp  dword ptr [g_msLoopExit]       // 0x48FD52 reloads EBX and EDI
    orig:
        inc  g_msSteps
        add  ebx, 1
        cmp  ebx, [esp + 0x10]
        jl   top
        jmp  dword ptr [g_msLoopExit]
    top:
        jmp  dword ptr [g_msLoopTop]
    }
}
// Prefetches the key data a node's pose code will read next, using last frame's addresses
// from its hint slot: the path record, keys i and i+1 of channels 0-2, and the 6 last keys.
static inline void PrefetchKeys(const KeyHint* h)
{
    if (!h->rec) return;
    const char* r = (const char*)h->rec;
    _mm_prefetch(r, _MM_HINT_T0);
    _mm_prefetch(r + 0x57, _MM_HINT_T0);                             // record may span 2 lines
    for (int ch = 0; ch < 3; ch++) {
        if (!h->arr[ch]) continue;
        const char* k = (const char*)h->arr[ch] + h->idx[ch] * 0x50;   // keys i and i+1: 160 bytes
        _mm_prefetch(k, _MM_HINT_T0);
        _mm_prefetch(k + 0x40, _MM_HINT_T0);
        _mm_prefetch(k + 0x80, _MM_HINT_T0);
        _mm_prefetch(k + 0x9F, _MM_HINT_T0);
    }
    for (int j = 0; j < 6; j++) if (h->last[j]) _mm_prefetch(h->last[j], _MM_HINT_T0);
}
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n);
// True if the call site still holds "call 0x497390" (E8 + rel32): signature check for KeyStub.
static bool KeySiteMatches(DWORD site)
{
    BYTE sig[5]; sig[0] = 0xE8; *(DWORD*)(sig + 1) = ADDR_KEYSEARCH - (site + 5);
    return BytesMatch(site, sig, 5);
}
// Points an existing 5-byte call instruction at a new target (the E8 opcode is kept).
static bool WriteCall(DWORD site, DWORD target)
{
    DWORD old;
    if (!VirtualProtect((void*)site, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    BYTE* p = (BYTE*)site;
    *(DWORD*)(p + 1) = target - (site + 5);                        // the call opcode stays
    VirtualProtect((void*)site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)site, 5);
    return true;
}

// Cached-frame visit of one root: idle roots are ruled out by a direct compare or the bit
// filter; the expected root runs its cached nodes' work in order with prefetching ahead.
// Returns false if the root order differs from the cache (caller walks this root in full); a
// change during the walk resumes a full walk right after the current node (WalkResume).
static bool CachedRoot(DWORD node)
{
    // v1.8.1: the next expected cached root is always in the relevant set (its cached nodes
    // and their ancestors were added by the same walk), so it needs no lookup. Any other root:
    // filter first, real lookup only on a filter hit. Same result as 1.8's RelLookup(node).
    if (g_cRootIdx < g_croots.size() && g_croots[g_cRootIdx].root == node) g_totRootDirect++;
    else {
        if (!FiltMaybe(node)) { g_totFiltSkip++; return true; }     // certainly not relevant: all idle
        g_totFiltPass++;
        if (!RelLookup(node)) { g_totFiltFalse++; return true; }    // filter false positive
    }
    if (g_cRootIdx >= g_croots.size() || g_croots[g_cRootIdx].root != node) {
        g_cfFallback = true; g_cfRootFallbacks++; g_totCfFallbacks++;   // root order changed
        return false;
    }
    const RootRec& r = g_croots[g_cRootIdx++];
    const DWORD* c = &g_cache[0];
    const bool pf = g_hasSSE;                                   // prefetch is an SSE instruction
    const bool pk = pf && g_keyOk && g_keyFast && g_keyPrefetch && g_hints.size() >= r.e;
    if (pf)                                                     // v1.7.6: warm the first few nodes
        for (DWORD k = r.b; k < r.e && k < r.b + g_pfDist; k++) {   // v1.9.7: distance setting
            PrefetchNode(c[k]);
            if (pk) PrefetchKeys(&g_hints[k]);
        }
    for (DWORD i = r.b; i < r.e; i++) {
        if (pf && i + g_pfDist < r.e) {                         // v1.9.7: distance setting
            PrefetchNode(c[i + g_pfDist]);                      // v1.7.6: all lines the work uses
            if (pk) PrefetchKeys(&g_hints[i + g_pfDist]);       // v1.9.1: and its key data
        }
        DWORD n = c[i];
        g_visits++;
        if (!IsActive(n)) continue;
        g_active++;
        g_hintCur = (i < g_hints.size()) ? &g_hints[i] : 0;
        CallSelf(n);                                            // v1.7.6: no per-node timer here
        g_hintCur = 0;
        if (g_walkDirtyNew) {                                   // a change during the walk: resume in full
            g_cfFallback = true; g_cfResumes++; g_totCfResumes++;
            if (!WalkResume(n, node)) {
                g_cfChainFails++;
                g_cacheBroken = true;
                Log(g_cacheLog, "CACHE OFF frame %lu: parent chain of %08lX did not reach root %08lX during a resume\n", g_frameNo, n, node);
            }
            return true;
        }
    }
    return true;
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
    if (mode == MODE_REPLACEMENT || mode == MODE_CACHED) {      // v1.7.5: + CACHED
        g_curRoot = node;
        if (g_frameCached && !g_cfFallback && CachedRoot(node)) { g_inWalk = 0; return; }
        size_t b = g_actual.size();
        Walk(node, false);
        if (g_censusOn) {                         // v1.7.5: per-root record for the cache / the check
            size_t e = g_actual.size();
            bool rel = g_relValid && RelLookup(node) != 0;
            if (e > b || rel) { RootRec rr = { node, (DWORD)b, (DWORD)e, rel, g_inLoose != 0, (BYTE)g_rootList, g_rootScene }; g_frameRoots.push_back(rr); }
        }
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

// v1.9.8: call the visit at 0x48FB50 exactly as the driver does (ECX = node, no stack arguments)
__declspec(naked) static void __cdecl CallVisitTop(DWORD /*node*/)
{
    __asm {
        push ebx
        push esi
        push edi
        push ebp
        mov  ecx, [esp + 20]
        mov  eax, 0x0048FB50
        call eax
        pop  ebp
        pop  edi
        pop  esi
        pop  ebx
        ret
    }
}
static const DWORD ADDR_LOOSE = 0x0048FE05;
static const BYTE  SIG_LOOSE[15] = { 0x74,0x13, 0x8B,0xCE, 0xE8,0x42,0xFD,0xFF,0xFF, 0x8B,0x36, 0x39,0x1E, 0x75,0xF3 };
static DWORD g_looseExit = 0x0048FE14;
static bool  g_looseOk;
static int   g_looseSkip = 1;               // v1.9.9: skip mode 2 = loose + scenes, 1 = loose only, 0 = off
static DWORD g_sceneVisits;               // v1.9.9: per window
static ULONGLONG g_totSceneVisits;
static DWORD g_looseVisits;               // per window: loose-list visits made (both paths)
static ULONGLONG g_totLooseVisits;
// Replaces the driver's loop over the loose-node list (manager +0x28). Cached frames visit only
// the cached roots marked loose, in order; full frames walk the list exactly like the game.
// If a cached root falls back to full walking, the rest of the list is walked from there.
static void __cdecl LooseLoopC(DWORD x)   // x: node to start at (the list ends at the node whose next is 0)
{
    g_rootList = 1; g_rootScene = 0;
    if (g_looseSkip && g_frameCached && !g_cfFallback) {
        while (g_cRootIdx < g_croots.size() && g_croots[g_cRootIdx].loose) {
            DWORD n = g_croots[g_cRootIdx].root;
            g_looseVisits++;
            CallVisitTop(n);                                   // -> TopLevelVisit -> CachedRoot
            if (g_cfFallback) {                                // full walking from here: resume the list after n
                g_inLoose = 1;
                for (DWORD y = *(volatile DWORD*)n; *(volatile DWORD*)y; y = *(volatile DWORD*)y) { g_looseVisits++; CallVisitTop(y); }
                g_inLoose = 0; g_rootList = 0;
                return;
            }
        }
        g_rootList = 0;
        return;
    }
    g_inLoose = 1;
    for (; *(volatile DWORD*)x; x = *(volatile DWORD*)x) { g_looseVisits++; CallVisitTop(x); }
    g_inLoose = 0; g_rootList = 0;
}

// v1.9.9: the scene lists (0x48FE1A-0x48FE5A): for each scene, roots at +8, then at +0x1C
static const DWORD ADDR_SCENES = 0x0048FE1A;
static const BYTE  SIG_SCENES[71] = { 0x8B,0x0D,0x4C,0x46,0x60,0x00,0x8B,0x79,0x18,0x83,0x3F,0x00,0x74,0x39,0x8B,0x77,0x08,
    0x83,0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x19,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x77,0x1C,0x83,
    0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x03,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x3F,0x83,0x3F,0x00,
    0x75,0xCD,0x8B,0x1D,0x08,0x47,0x60,0x00 };
static DWORD g_scenesExit = 0x0048FE5B;   // mov ebx,[0x604708], then the 0x1000 list
static bool  g_scenesOk;
static void SceneListFull(DWORD scene, int list, DWORD start)      // visit start .. end of that list
{
    g_rootList = list; g_rootScene = scene;
    for (DWORD y = start; *(volatile DWORD*)y; y = *(volatile DWORD*)y) { g_sceneVisits++; CallVisitTop(y); }
}
static void ScenesFullFrom(DWORD scene)                            // this scene and all after it, in full
{
    for (; *(volatile DWORD*)scene; scene = *(volatile DWORD*)scene) {
        SceneListFull(scene, 2, *(volatile DWORD*)(scene + 0x08));
        SceneListFull(scene, 3, *(volatile DWORD*)(scene + 0x1C));
    }
}
// Replaces the driver's loop over every scene's root lists (+8, then +0x1C). Same scheme as
// LooseLoopC: cached frames visit only cached scene roots; a fallback continues the full walk
// exactly where the game would be (rest of this list, the scene's other list, later scenes).
static void __cdecl SceneLoopC(void)
{
    DWORD first = *(volatile DWORD*)(*(volatile DWORD*)0x0060464C + 0x18);
    if (g_looseSkip >= 2 && g_frameCached && !g_cfFallback) {
        while (g_cRootIdx < g_croots.size()) {
            const RootRec r = g_croots[g_cRootIdx];
            if (r.list != 2 && r.list != 3) break;                 // not from a scene list: leave it to the end check
            g_rootList = r.list; g_rootScene = r.scene;
            g_sceneVisits++;
            CallVisitTop(r.root);                                  // -> TopLevelVisit -> CachedRoot
            if (g_cfFallback) {                                    // continue in full exactly where the game would be
                SceneListFull(r.scene, r.list, *(volatile DWORD*)r.root);
                if (r.list == 2) SceneListFull(r.scene, 3, *(volatile DWORD*)(r.scene + 0x1C));
                ScenesFullFrom(*(volatile DWORD*)r.scene);
                g_rootList = 0;
                return;
            }
        }
        g_rootList = 0;
        return;
    }
    ScenesFullFrom(first);
    g_rootList = 0;
}
// HOOK CONTRACT  0x48FE1A (driver's scene-list loops), entered by a jmp. pushad / popad keep
//   every register; SceneLoopC does the visits; continues at 0x48FE5B. Signature: SIG_SCENES.
__declspec(naked) static void Hook_Scenes(void)   // at 0x48FE1A
{
    __asm {
        pushad
        call SceneLoopC
        popad
        jmp  dword ptr [g_scenesExit]
    }
}
// HOOK CONTRACT  0x48FE07 (driver's loose-list loop), entered by a jmp. In: ESI = first node.
//   pushad / popad keep every register; LooseLoopC does the visits; continues at 0x48FE14.
//   Signature: SIG_LOOSE.
__declspec(naked) static void Hook_Loose(void)   // at 0x48FE07; ESI = node to visit next
{
    __asm {
        pushad
        push esi
        call LooseLoopC
        add  esp, 4
        popad
        jmp  dword ptr [g_looseExit]   // 0x48FE14: mov ebx,[0x604708] and the scene lists
    }
}
// HOOK CONTRACT  0x48FB50 (per-node visit, thiscall ECX = node), entered by a jmp at its start.
//   Top-level calls from the driver (g_inWalk == 0) go to TopLevelVisit, which may walk the
//   subtree itself; nested calls (inside the game's own recursion) are counted, recorded in
//   COMPARE, and continue in the original code through the trampoline. Flags and registers are
//   preserved where the original code needs them. Signature: SIG_VISIT.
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
static const char* WALK_SPOKEN[] = { "Original", "Compare", "Replacement", "Cached" };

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

// Reads CPUID / XGETBV once at start: SSE..AVX-512 flags and whether Windows saves AVX state.
// Every SIMD path and every prefetch is gated on these flags.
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

// Calls the game's own rotation interpolation (via the trampoline) with its register
// convention: EDI = A, ECX = B, ESI = result buffer, t on the stack (caller pops).
__declspec(noinline) static void CallOrigSlerp(const int* a, const int* b, int* result, int t)
{
    __asm {
        push esi
        push edi
        push ebx
        mov  edi, a
        mov  ecx, b
        mov  esi, result
        push t
        call dword ptr [g_trampSlerp]
        add  esp, 4
        pop  ebx
        pop  edi
        pop  esi
    }
}

// Runs one of our rotation-maths implementations (AVX+FMA, SSE2, or the bit-exact C port).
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
#define SPEECH_CHARS 512                   // v1.18.1: was 200 (see Announce)
static wchar_t g_speechText[SPEECH_CHARS];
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
        wchar_t txt[SPEECH_CHARS];
        EnterCriticalSection(&g_speechCs);
        wcsncpy_s(txt, SPEECH_CHARS, g_speechText, _TRUNCATE);                  // v1.18.1: never fails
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

// Speaks a short status line on the speech thread (never blocks the game), or beeps if speech
// is off or unavailable. The text is cut to fit the speech buffer (see the 1.18.1 crash).
static void Announce(const char* text, int beepKind)
{
    if (g_voice && g_speechEvent && g_speechState >= 0) {
        EnterCriticalSection(&g_speechCs);
        // v1.18.1 fix: 1.18.1's first build crashed at injection (c0000409, invalid parameter):
        // its longer "ready" line (over 200 characters) did not fit, MultiByteToWideChar wrote no
        // ending zero, and wcscpy_s in the speech thread stopped the process. Now the text is cut
        // to fit first and the buffer always ends in a zero.
        char cut[SPEECH_CHARS];
        _snprintf_s(cut, sizeof(cut), _TRUNCATE, "%s", text);
        if (!MultiByteToWideChar(CP_ACP, 0, cut, -1, g_speechText, SPEECH_CHARS)) g_speechText[0] = 0;
        g_speechText[SPEECH_CHARS - 1] = 0;
        LeaveCriticalSection(&g_speechCs);
        SetEvent(g_speechEvent);
    } else {
        HANDLE h = CreateThread(NULL, 0, BeepThread, (LPVOID)(INT_PTR)beepKind, 0, NULL);
        if (h) CloseHandle(h);
    }
}

// Builds the spoken description of the current rotation-maths path ("Math: Auto, A V X").
static void MathSpoken(char* buf, size_t n)
{
    if (g_mathPath == MP_AUTO)
        _snprintf_s(buf, n, _TRUNCATE, "Math: Auto, %s", MP_SPOKEN[g_mathActive]);
    else
        _snprintf_s(buf, n, _TRUNCATE, "Math: %s", MP_SPOKEN[g_mathPath]);
}

typedef void (__cdecl *DriverFn)(void);

// ===========================================================================
// v1.6/v1.7: change hooks. v1.7: each call is checked against a rule (see DESIGN.md
// section 2) and marks the cache dirty only if it can change the cached list; then the
// game's own code runs, unchanged.
// ===========================================================================
#define NUM_CHG 18                             // v1.7.3: + ListSort
enum { R_NEVER, R_ALWAYS, R_NOT_CACHED, R_RELEVANT, R_ROOTOP, R_CREATE };   // v1.7 rules (+ v1.7.5 R_ROOTOP, v1.10 R_CREATE)
enum { L_NONE, L_ESI, L_EAX, L_ECX, L_ARG1 };                   // v1.7 where the node is
static const char* RULE_NAMES[] = { "count only / special", "always", "if not cached", "if relevant", "if relevant non-root / pending", "new node active at walk (v1.10)" };
static volatile ULONG g_chgCalls[NUM_CHG];     // total calls since load
static volatile BYTE  g_chgDirty[NUM_CHG];     // said "dirty" since the last walk start
static volatile BYTE  g_chgCalled[NUM_CHG];    // v1.7: called at all since the last walk start
static volatile DWORD g_chgCaller[NUM_CHG];    // last return address seen
static DWORD g_chgTramp[NUM_CHG];
static ULONGLONG g_chgDuringWalk[NUM_CHG];     // calls made while the walk was running
static ULONGLONG g_chgDirtyFrames[NUM_CHG];    // census frames this hook made dirty
static ULONGLONG g_chgRelevant[NUM_CHG], g_chgIrrelevant[NUM_CHG];
static ULONG g_chgWindowBase;                  // total calls at the last log line
static ULONGLONG g_relWindowBase, g_irrWindowBase;

static void __cdecl ChgCheck(int i, DWORD* r);

// v1.7 stub: save all registers, call ChgCheck(index, saved registers), restore, then jump
// to the game's code. Saved block (pushad): [0]EDI [1]ESI [2]EBP [3]ESP [4]EBX [5]EDX
// [6]ECX [7]EAX, then [8] return address, [9] first stack argument.
#define CHG_STUB(IDX) __declspec(naked) static void ChgStub##IDX(void) { __asm { \
    __asm pushad \
    __asm mov  eax, esp \
    __asm push eax \
    __asm push IDX \
    __asm call ChgCheck \
    __asm add  esp, 8 \
    __asm popad \
    __asm jmp  dword ptr [g_chgTramp + 4*IDX] } }
CHG_STUB(2)  CHG_STUB(3)  CHG_STUB(4)  CHG_STUB(5)
CHG_STUB(6)  CHG_STUB(7)  CHG_STUB(8)  CHG_STUB(9)  CHG_STUB(10) CHG_STUB(11)
CHG_STUB(12) CHG_STUB(13) CHG_STUB(14) CHG_STUB(15) CHG_STUB(16)

// HOOK CONTRACT  0x47D250 (per-object root-list sort, cdecl, one argument = list header).
//   Wrapper: SortPre, then the game's sort through the trampoline with the same argument, then
//   SortPost; returns to the caller. Signature: CHG[17].sig.
static void Hook_ListSort(void);               // v1.7.3: defined after the relevant-set helpers
static void Hook_StartA(void);                 // v1.7.4: wrappers, defined below
static void Hook_StartB(void);
struct ChgHook {
    DWORD addr; int steal; int rule; int loc; const char* name; void (*stub)(void);
    BYTE sig[16];
};
// steal = whole instructions, no relative branches (except 0x48A890: see MakeTramp48A890).
// Node locations from the disassembly / Ghidra (DESIGN.md section 2, R5).
static const ChgHook CHG[NUM_CHG] = {
 {0x0048F1E0,5,R_NEVER,     L_ESI, "StartAnimA",     Hook_StartA,  {0x51,0x8B,0x44,0x24,0x08,0x53,0x55,0x8B,0xAE,0xE8,0x01,0x00,0x00,0x57,0x8B,0x38}},
 {0x0048F3E0,9,R_NEVER,     L_ESI, "StartAnimB",     Hook_StartB,  {0x51,0x8B,0x0F,0x89,0x86,0x5C,0x02,0x00,0x00,0x6B,0xC0,0x58,0x89,0x8E,0x58,0x02}},
 {0x0048F460,6,R_NEVER,     L_ESI, "StopAnim",       ChgStub2,  {0x8B,0x86,0xF4,0x01,0x00,0x00,0xA9,0x00,0x02,0x00,0x00,0x75,0x3E,0xA8,0x40,0x74}},
 {0x0048F730,7,R_ALWAYS,    L_ARG1,"KeyframeEvent",  ChgStub3,  {0x6A,0xFF,0x68,0x20,0x02,0x53,0x00,0x64,0xA1,0x00,0x00,0x00,0x00,0x50,0x64,0x89}},
 {0x004875B0,5,R_CREATE,    L_NONE,"NodeCreateA",    ChgStub4,  {0x51,0x53,0x55,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0x84,0xA2,0x08,0x00}},
 {0x00488E40,8,R_CREATE,    L_NONE,"NodeCreateB",    ChgStub5,  {0x51,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0xF6,0x89,0x08,0x00,0x8B,0xF8}},
 {0x00489510,8,R_CREATE,    L_NONE,"NodeCreateExt",  ChgStub6,  {0x53,0x56,0x57,0xBE,0x90,0x07,0x00,0x00,0x56,0xE8,0x26,0x83,0x08,0x00,0x8B,0xF8}},
 {0x0047A690,6,R_ALWAYS,    L_NONE,"NodeClone",      ChgStub7,  {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0xA4,0x02,0x00,0x00,0x53,0x56,0x8B,0x75}},
 {0x0048A640,6,R_ROOTOP,    L_EAX, "AttachToObjA",   ChgStub8,  {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x57,0x8B,0xF8,0x8B,0x47,0x1C,0x85,0xC0,0x74}},
 {0x0048A7C0,6,R_RELEVANT,  L_EAX, "AttachToParent", ChgStub9,  {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x08,0x50,0x8B,0xCE,0xE8,0x5E,0xFF}},
 {0x0048A840,6,R_ROOTOP,    L_EAX, "AttachToObjB",   ChgStub10, {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x05,0xE8,0x41,0x00,0x00,0x00,0x8B}},
 {0x0048A730,6,R_ROOTOP,    L_ECX, "DetachFromObj",  ChgStub11, {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x8B,0xF1,0x39,0x5E,0x1C,0x57,0x75,0x72,0x83}},
 {0x0048A890,6,R_ROOTOP,    L_ESI, "DetachToLoose",  ChgStub12, {0xF6,0x40,0x18,0x01,0x74,0x35,0x8B,0x86,0x78,0x02,0x00,0x00,0x85,0xC0,0x74,0x24}},
 {0x00488480,6,R_RELEVANT,  L_ARG1,"NodeDestroy",    ChgStub13, {0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x51,0x53,0x8B,0x5D,0x08,0x8B,0x83,0xA8,0x01,0x00}},
 {0x00489680,6,R_RELEVANT,  L_EAX, "NodeDestroyExt", ChgStub14, {0x53,0x56,0x8B,0xF0,0x33,0xDB,0xF6,0x86,0xF4,0x01,0x00,0x00,0x40,0x57,0x74,0x39}},
 {0x0048A390,6,R_ALWAYS,    L_NONE,"ObjectDestroy",  ChgStub15, {0x51,0x55,0x8B,0x6C,0x24,0x0C,0x8B,0x45,0x08,0x83,0x38,0x00,0x56,0x57,0x74,0x11}},
 {0x00416310,6,R_NEVER,     L_NONE,"SetLinkDirect",  ChgStub16, {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0x94,0x00,0x00,0x00,0x53,0x8B,0x5D,0x08}},
 // v1.7.3: wrapper hook (Hook_ListSort below); rule handled there
 {0x0047D250,5,R_NEVER,     L_NONE,"ListSort",       Hook_ListSort, {0x53,0x8B,0x5C,0x24,0x08,0x56,0x8B,0x33,0x33,0xC0,0x39,0x06,0x89,0x44,0x24,0x0C}},
};
static bool g_chgOk;                           // all 17 hooked (all-or-nothing)

// v1.7.1: relevant set (RelTable, RelLookup, RebuildCache, InvalidateCache) is defined
// before the walker, which now builds it.

// v1.7.3: animation starts on nodes that are not cached: in the tree (visited by the last
// walk) or not, and a few samples followed up after the next walk.
static ULONGLONG g_startInTree, g_startOffTree;
struct StartSampleRec { DWORD node, hook, caller, frame, inTree; };
static StartSampleRec g_ss[8]; static int g_ssN, g_ssLogged;
// Records a few animation starts on non-cached nodes (and whether they were in the tree) for
// the follow-up check after the next walk (diagnostics, 1.7.3).
static void StartSample(DWORD node, int hook, DWORD caller)
{
    bool inTree = g_pendModeFrame != 1 && g_treeValid && TreeLookup(node);   // v1.12: not known in PendMode 1
    if (g_pendModeFrame != 1) { if (inTree) g_startInTree++; else g_startOffTree++; }
    if (g_ssLogged < 60 && g_ssN < 8) {
        StartSampleRec& s = g_ss[g_ssN++];
        s.node = node; s.hook = hook; s.caller = caller; s.frame = g_frameNo; s.inTree = inTree;
    }
}

// v1.7.4: nodes that started an animation while not in the scene tree, with their
// parent chains. Attach / detach / destroy of one of them marks the cache dirty.
static RelTable g_pend;
static bool  g_pendAll;                        // overflow: treat every attach / detach as dirty
static DWORD g_pendCount;
static std::vector<DWORD> g_pendList;          // v1.7.5: started nodes behind the set (for pruning)
static ULONGLONG g_startStopped, g_startCached, g_startNew;
static void PendChain(DWORD n);
static void PendAdd(DWORD n)
{
    if (g_pendAll) return;
    if (g_pendList.size() >= 65536) { g_pendAll = true; return; }
    g_pendList.push_back(n);
    PendChain(n);
}
static void PendChain(DWORD n)
{
    if (!g_pend.curGen) g_pend.curGen = 1;
    for (int d = 0; n && d < MAX_DEPTH; d++) {
        if (!RelInsert(&g_pend, n, 1)) break;
        n = RD(n + 0x18);
    }
    if (g_pend.count > REL_SIZE / 2) g_pendAll = true;
}
// Is node k in the pending set (animation started while not in the scene tree)? Overflow of the
// set makes every node count as pending (safe direction: more cache rebuilds).
static BYTE PendLookup(DWORD k)
{
    if (g_pendAll) return 1;
    if (!g_pend.curGen) return 0;
    DWORD h = RelHash(k);
    for (;;) {
        if (g_pend.gen[h] != g_pend.curGen) return 0;
        if (g_pend.key[h] == k) return 1;
        h = (h + 1) & (REL_SIZE - 1);
    }
}
// v1.7.5: at every rebuild, drop pending nodes that are now in the scene tree (just walked)
// and rebuild the set (parent chains may have changed).
static BYTE TreeBuildLookup(DWORD k)
{
    RelTable* t = g_treeBuild;
    if (!t->valid) return 1;                   // unknown: keep everything
    DWORD h = RelHash(k);
    for (;;) {
        if (t->gen[h] != t->curGen) return 0;
        if (t->key[h] == k) return 1;
        h = (h + 1) & (REL_SIZE - 1);
    }
}
// At each cache rebuild: drops pending nodes the walk has now seen in the tree, keeps the rest
// (when unsure a node is kept), and rebuilds the set with fresh parent chains. In PendMode 2
// the old and new methods are both evaluated and disagreements counted (pend_unsafe).
static void PendPrune(void)
{
    if (g_pendAll) return;
    size_t w = 0;
    for (size_t i = 0; i < g_pendList.size(); i++) {
        DWORD n = g_pendList[i];
        bool keep;
        if (g_pendModeFrame == 1) keep = !PseenWasSeen(n);
        else {
            keep = !TreeBuildLookup(n);                                       // 1.7.5 rule (modes 0, 2)
            if (g_pendModeFrame == 2) {
                bool newKeep = !PseenWasSeen(n);
                if (keep && !newKeep) { g_pendUnsafeWin++; g_totPendUnsafe++; }
                if (!keep && newKeep) { g_pendExtraWin++; g_totPendExtra++; }
            }
        }
        if (keep) g_pendList[w++] = n; else { g_pendPrunedWin++; g_totPendPruned++; }
    }
    g_pendList.resize(w);
    g_pend.curGen++; g_pend.count = 0;
    for (size_t i = 0; i < w; i++) PendChain(g_pendList[i]);
}
static void PendForget(DWORD n)                // node destroyed
{
    for (size_t i = 0; i < g_pendList.size(); i++)
        if (g_pendList[i] == n) { g_pendList[i] = g_pendList.back(); g_pendList.pop_back(); break; }
}
static void StartSample(DWORD node, int hook, DWORD caller);
// After the game's StartAnimA / StartAnimB returned.
static void __cdecl StartPost(DWORD node, int i, DWORD caller)
{
    g_chgCalls[i]++; g_chgCalled[i] = 1; g_chgCaller[i] = caller;
    bool dirty;
    if (!g_relValid || !node) dirty = true;
    else if (RelLookup(node) & 1) { dirty = false; g_startCached++; }          // already cached
    else if (!IsActive(node)) { dirty = false; g_startStopped++; }             // stopped again at once: no work
    else {
        dirty = true; g_startNew++;
        PendAdd(node);                         // v1.7.5: every new active start (pruned at rebuild if in the tree)
        StartSample(node, i, caller);
    }
    if (dirty) { g_chgRelevant[i]++; g_chgDirty[i] = 1; if (g_inWalk) g_walkDirtyNew = 1; }
    else g_chgIrrelevant[i]++;
}
// 0x48F1E0: ESI = node, ECX / EDX inputs, 3 stack arguments, callee pops (ret 0Ch), returns AL.
__declspec(naked) static void Hook_StartA(void)
{
    __asm {
        push esi                            ; keep the node
        push dword ptr [esp + 16]           ; argument 3
        push dword ptr [esp + 16]           ; argument 2
        push dword ptr [esp + 16]           ; argument 1
        call dword ptr [g_chgTramp + 0]     ; the game's StartAnimA (pops its 3 arguments)
        push eax                            ; keep the result
        push dword ptr [esp + 8]            ; caller (our return address)
        push 0
        push dword ptr [esp + 12]           ; node
        call StartPost
        add  esp, 12
        pop  eax
        add  esp, 4
        ret  12
    }
}
// 0x48F3E0: ESI = node, EAX / EDI inputs, no stack arguments, returns AL.
__declspec(naked) static void Hook_StartB(void)
{
    __asm {
        push esi
        call dword ptr [g_chgTramp + 4]     ; the game's StartAnimB
        push eax
        push dword ptr [esp + 8]            ; caller
        push 1
        push dword ptr [esp + 12]           ; node
        call StartPost
        add  esp, 12
        pop  eax
        add  esp, 4
        ret
    }
}

// v1.10: nodes created since the last walk (recorded at the creation functions' success return)
#define NEW_MAX 4096
static DWORD g_newNodes[NEW_MAX];
static volatile LONG g_newN;
static volatile LONG g_newOverflow;
static int   g_partialCreate = 1;          // 0 off, 1 shadow, 2 on
static DWORD g_newWin, g_newActiveWin, g_createOnlyWin, g_shadowOkWin, g_shadowBadWin, g_shadowFbWin;   // per window
static ULONGLONG g_totNew, g_totNewActive, g_totCreateOnly, g_totShadowOk, g_totShadowBad, g_totShadowFb;
static int   g_shadowDetails;
#define SHADOW_BIT 0x40000000u
// Remembers a node created since the last walk (called at the creation functions' success
// returns). The next walk decides whether it matters (AnyNewActive).
static void __cdecl NewNodeRecord(DWORD n)
{
    LONG k = InterlockedIncrement(&g_newN) - 1;
    if (k < NEW_MAX) g_newNodes[k] = n; else g_newOverflow = 1;
}
static void NewNodeForget(DWORD n)         // destroyed before the walk looked at it
{
    LONG c = g_newN < NEW_MAX ? g_newN : NEW_MAX;
    for (LONG k = 0; k < c; k++) if (g_newNodes[k] == n) g_newNodes[k] = 0;
}
static bool AnyNewActive(LONG c)           // SEH: unreadable counts as active (full frame)
{
    __try {
        for (LONG k = 0; k < c; k++) { DWORD n = g_newNodes[k]; if (n && IsActive(n)) return true; }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
    return false;
}
static DWORD g_newBackA = 0x004876E3, g_newBackB = 0x00488F1A, g_newBackX = 0x00489661;
static const DWORD NEW_SITES[3] = { 0x004876DE, 0x00488F15, 0x0048965C };
static const BYTE  NEW_SIGS[3][5] = { {0x8B,0xC3,0x5F,0x5E,0x5D}, {0x8B,0xC7,0x5F,0x5E,0x59}, {0x8B,0xC7,0x5F,0x5E,0x5B} };
static bool g_newOk;
// HOOK CONTRACT  NodeCreateA success return 0x4876DE, entered by a jmp. In: EBX = new node.
//   Records the node (registers kept by pushad / popad), then re-executes the displaced
//   "mov eax,ebx / pop edi / pop esi / pop ebp" and continues at 0x4876E3. Signature: NEW_SIGS[0].
__declspec(naked) static void Hook_NewA(void)   // NodeCreateA: node in EBX
{
    __asm {
        pushad
        push ebx
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, ebx
        pop  edi
        pop  esi
        pop  ebp
        jmp  dword ptr [g_newBackA]
    }
}
// HOOK CONTRACT  NodeCreateB success return 0x488F15. In: EDI = new node. Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ecx", continues at 0x488F1A. Signature: NEW_SIGS[1].
__declspec(naked) static void Hook_NewB(void)   // NodeCreateB: node in EDI
{
    __asm {
        pushad
        push edi
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, edi
        pop  edi
        pop  esi
        pop  ecx
        jmp  dword ptr [g_newBackB]
    }
}
// HOOK CONTRACT  NodeCreateExt success return 0x48965C. In: EDI = new node. Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ebx", continues at 0x489661. Signature: NEW_SIGS[2].
__declspec(naked) static void Hook_NewX(void)   // NodeCreateExt: node in EDI
{
    __asm {
        pushad
        push edi
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, edi
        pop  edi
        pop  esi
        pop  ebx
        jmp  dword ptr [g_newBackX]
    }
}
static void* const NEW_STUBS[3] = { (void*)&Hook_NewA, (void*)&Hook_NewB, (void*)&Hook_NewX };

// Common handler of the change hooks: finds the node the game function works on (from the
// saved registers / first argument, per CHG table), applies that hook's rule and marks the
// cache dirty only if the change can affect the cached list. The game's code then runs unchanged.
static void __cdecl ChgCheck(int i, DWORD* r)
{
    g_chgCalls[i]++;
    g_chgCalled[i] = 1;
    g_chgCaller[i] = r[8];
    const ChgHook& h = CHG[i];
    DWORD node = 0;
    switch (h.loc) {
    case L_ESI:  node = r[1]; break;
    case L_EAX:  node = r[7]; break;
    case L_ECX:  node = r[6]; break;
    case L_ARG1: node = r[9]; break;
    }
    if ((i == 13 || i == 14) && node) { PendForget(node); NewNodeForget(node); }   // v1.7.5 / v1.10: destroyed
    bool dirty;
    if (h.rule == R_NEVER) dirty = false;
    else if (h.rule == R_CREATE) dirty = g_partialCreate == 0 || !g_newOk;      // v1.10: decided at the next walk
    else if (h.rule == R_ALWAYS) dirty = true;
    else if (!g_relValid || !node) dirty = true;           // no cache to protect / unknown node
    else {
        BYTE f = RelLookup(node);
        bool hit;
        if (h.rule == R_NOT_CACHED) hit = !(f & 1);
        else if (h.rule == R_ROOTOP) {
            // A root node (parent 0) moving between root lists cannot change any subtree: the
            // cached walk checks the root order itself. DetachFromObj (11) only moves ROOT
            // nodes (to the loose list); for a child node it just clears the owner field.
            hit = PendLookup(node) || (i != 11 && f != 0 && RD(node + 0x18) != 0);
        }
        else hit = f != 0 || PendLookup(node);                                   // v1.7.4: + pending
        if (hit) g_chgRelevant[i]++; else g_chgIrrelevant[i]++;
        dirty = hit;

    }
    if (dirty) { g_chgDirty[i] = 1; if (g_inWalk) g_walkDirtyNew = 1; }
}

// v1.7.3: wrapper for the game's root-list sort 0x47D250 (cdecl, one argument: the list).
// Before: record the relevant nodes of the list in order; after: compare.
#define SORT_MAX 4096
static DWORD g_sortBefore[SORT_MAX]; static int g_sortN; static bool g_sortTooLong;
static ULONGLONG g_sortChanged, g_sortSame;
// Before the game's root-list sort (0x47D250): records the order of the relevant nodes in the list.
static void __cdecl SortPre(DWORD list)
{
    g_chgCalls[17]++; g_chgCalled[17] = 1;
    g_sortN = 0; g_sortTooLong = false;
    if (!g_relValid || !list) return;
    for (DWORD x = RD(list); x && RD(x); x = RD(x)) {
        if (RelLookup(x)) { if (g_sortN < SORT_MAX) g_sortBefore[g_sortN++] = x; else { g_sortTooLong = true; break; } }
    }
}
// After the sort: marks the cache dirty only if the relevant nodes' order actually changed.
static void __cdecl SortPost(DWORD list)
{
    if (!g_relValid || !list) return;
    bool changed = g_sortTooLong;
    int k = 0;
    for (DWORD x = RD(list); !changed && x && RD(x); x = RD(x)) {
        if (RelLookup(x)) { if (k >= g_sortN || g_sortBefore[k] != x) changed = true; k++; }
    }
    if (k != g_sortN) changed = true;
    if (changed) { g_sortChanged++; g_chgRelevant[17]++; g_chgDirty[17] = 1; if (g_inWalk) g_walkDirtyNew = 1; }
    else { g_sortSame++; g_chgIrrelevant[17]++; }
}
__declspec(naked) static void Hook_ListSort(void)
{
    __asm {
        mov  eax, dword ptr [esp + 4]      ; list
        push eax
        call SortPre
        add  esp, 4
        push dword ptr [esp + 4]           ; call the game's sort with the same argument
        call dword ptr [g_chgTramp + 4*17]
        add  esp, 4
        push dword ptr [esp + 4]
        call SortPost
        add  esp, 4
        ret
    }
}

static DWORD TakeMask(volatile BYTE* a)        // bit i = flag i set; clears the flags
{
    DWORD m = 0;
    for (int i = 0; i < NUM_CHG; i++) if (a[i]) { m |= 1u << i; a[i] = 0; }
    return m;
}
// Turns a bit mask of change hooks into a readable "NodeDestroy+StartAnimA" string for the logs.
static void HookNames(DWORD m, char* buf, size_t n)
{
    buf[0] = 0;
    for (int i = 0; i < NUM_CHG; i++)
        if (m & (1u << i)) { if (buf[0]) strncat_s(buf, n, "+", _TRUNCATE); strncat_s(buf, n, CHG[i].name, _TRUNCATE); }
    if (!buf[0]) strncpy_s(buf, n, "none", _TRUNCATE);
}

// --- census counters (per log window) ---
static int   g_projectEvery = 10, g_maxCacheDetails = 200, g_cacheDetails, g_stackEvery = 50;
static DWORD g_cenFrames, g_cenHits, g_cenRebuilds, g_cenResumes, g_cenUncovered, g_cenSkipped;
static ULONGLONG g_cenCacheSum, g_cenActualSum;
static DWORD g_projFrames; static unsigned __int64 g_projTicks; static volatile DWORD g_projSink;
static ULONGLONG g_totFrames, g_totHits, g_totResumes, g_totUncovered, g_totRebuilds;
static ULONGLONG g_lastHookDump;

// Read-only pass over the cached list, timed (projected cost of a cached walk's traversal).
static void ProjectPass(void)
{
    size_t n = g_cache.size();
    if (!n) return;
    const DWORD* c = &g_cache[0];
    DWORD sink = 0;
    unsigned __int64 t0 = __rdtsc();
    for (size_t i = 0; i < n; i++) {
        if (g_hasSSE && i + 8 < n) {               // prefetch is an SSE instruction
            DWORD p = c[i + 8];
            _mm_prefetch((const char*)(p + 0x1F4), _MM_HINT_T0);
            _mm_prefetch((const char*)(p + 0x258), _MM_HINT_T0);
        }
        DWORD nd = c[i];
        sink += RD(nd + 0x258) ^ RD(nd + 0x1F4);
    }
    g_projTicks += __rdtsc() - t0;
    g_projFrames++;
    g_projSink += sink;
}

// The first `limit` nodes that did work must appear in the cache in the same order.
// Pointer comparison only.
static size_t CoveredUpTo(size_t limit)
{
    size_t j = 0, n = g_cache.size(), i;
    for (i = 0; i < limit; i++) {
        DWORD a = g_actual[i];
        while (j < n && g_cache[j] != a) j++;
        if (j == n) break;
        j++;
    }
    return i;
}

// ===========================================================================
// v1.7.2: writer trace with CPU data breakpoints (debug registers), game thread only.
// ===========================================================================
static int    g_writerTrace = 1;               // ini WriterTrace
static DWORD  g_mainTid;                       // game thread (set on the first driver call)
static HANDLE g_mainThread, g_dbgEvent, g_dbgDone;
static volatile DWORD g_dbgAddr[4];            // addresses to watch (4 bytes each), 0 = unused
static volatile LONG  g_dbgArmed, g_dbgArms;   // currently armed / times armed
static ULONGLONG g_dbgArmedAt;
static PVOID  g_veh;
struct WriteHit { DWORD eip, esp0, esp1, esp2, ebpRet, which, frame, inWalk; };
#define MAX_HITS 256
static WriteHit g_hits[MAX_HITS];
static volatile LONG g_hitCount, g_hitLogged;
static volatile LONG g_hitTotal;

// Vectored exception handler for the writer trace: on a data-breakpoint hit (single step,
// game thread, armed) records the writing instruction and a few return addresses.
static LONG CALLBACK WriterVeh(PEXCEPTION_POINTERS ep)
{
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    if (GetCurrentThreadId() != g_mainTid) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = ep->ContextRecord;
    DWORD which = c->Dr6 & 0xF;
    if (!which || !g_dbgArmed) return EXCEPTION_CONTINUE_SEARCH;
    InterlockedIncrement(&g_hitTotal);
    LONG k = g_hitCount;
    if (k < MAX_HITS) {
        WriteHit& h = g_hits[k];
        h.eip = (DWORD)ep->ExceptionRecord->ExceptionAddress;   // instruction after the write
        h.which = which; h.frame = g_frameNo; h.inWalk = (DWORD)g_inWalk;
        h.esp0 = h.esp1 = h.esp2 = h.ebpRet = 0;
        __try {
            const DWORD* sp = (const DWORD*)c->Esp;
            h.esp0 = sp[0]; h.esp1 = sp[1]; h.esp2 = sp[2];
            if (c->Ebp) h.ebpRet = ((const DWORD*)c->Ebp)[1];
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        g_hitCount = k + 1;
    }
    c->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Helper thread: sets / clears the game thread's debug registers (a thread cannot safely
// change its own debug registers with SetThreadContext).
static DWORD WINAPI DbgThread(LPVOID)
{
    for (;;) {
        WaitForSingleObject(g_dbgEvent, INFINITE);
        if (!g_mainThread) continue;
        if (SuspendThread(g_mainThread) == (DWORD)-1) continue;
        CONTEXT c; memset(&c, 0, sizeof(c));
        c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(g_mainThread, &c)) {
            c.Dr0 = g_dbgAddr[0]; c.Dr1 = g_dbgAddr[1]; c.Dr2 = g_dbgAddr[2]; c.Dr3 = g_dbgAddr[3];
            DWORD dr7 = 0;
            for (int i = 0; i < 4; i++)
                if (g_dbgAddr[i])
                    dr7 |= (1u << (i * 2)) | (1u << (16 + i * 4)) | (3u << (18 + i * 4));   // local enable, write, 4 bytes
            c.Dr7 = dr7; c.Dr6 = 0;
            SetThreadContext(g_mainThread, &c);
        }
        ResumeThread(g_mainThread);
    }
}

static void ArmWatch(DWORD a0, DWORD a1, DWORD a2, DWORD a3)   // all 0 = disarm
{
    if (!g_dbgEvent) return;
    g_dbgAddr[0] = a0; g_dbgAddr[1] = a1; g_dbgAddr[2] = a2; g_dbgAddr[3] = a3;
    g_dbgArmed = (a0 | a1 | a2 | a3) ? 1 : 0;
    SetEvent(g_dbgEvent);
}

// The sibling subtrees that swapped: walk up from A and B (parent pointers, verified in
// 1.7.1) to their first common ancestor; the two nodes just below it are the siblings.
static void WatchSwap(DWORD a, DWORD b)
{
    if (!g_writerTrace || g_dbgArmed || g_dbgArms >= 10 || !a || !b) return;
    DWORD ca[64], cb[64]; int na = 0, nb = 0;
    for (DWORD x = a; x && na < 64; x = RD(x + 0x18)) ca[na++] = x;
    for (DWORD x = b; x && nb < 64; x = RD(x + 0x18)) cb[nb++] = x;
    int i = na - 1, j = nb - 1;                  // compare from the roots down
    while (i >= 0 && j >= 0 && ca[i] == cb[j]) { i--; j--; }
    if (i < 0 || j < 0) return;                  // one is an ancestor of the other
    DWORD sa = ca[i], sb = cb[j];
    ArmWatch(sa, sa + 4, sb, sb + 4);            // next and prev links of both
    g_dbgArms++;
    g_dbgArmedAt = GetTickCount64();
    Log(g_cacheLog, "WATCH armed (#%ld) frame %lu: sibling subtrees %08lX (from %08lX) and %08lX (from %08lX), common parent %08lX; watching next/prev of both\n",
        g_dbgArms, g_frameNo, sa, a, sb, b, (i + 1 < na) ? ca[i + 1] : 0);
}

static void FlushHits(ULONGLONG now)           // main thread, outside the handler
{
    LONG n = g_hitCount;
    while (g_hitLogged < n) {
        const WriteHit& h = g_hits[g_hitLogged++];
        Log(g_cacheLog, "WRITE-HIT frame %lu: after-eip %08lX watch %lu in-walk %lu  stack %08lX %08lX %08lX  [ebp+4] %08lX\n",
            h.frame, h.eip, h.which, h.inWalk, h.esp0, h.esp1, h.esp2, h.ebpRet);
    }
    if (g_dbgArmed && (now - g_dbgArmedAt > 120000 || g_hitTotal > 200)) {   // keep each watch 2 min or 200 hits
        ArmWatch(0, 0, 0, 0);
        Log(g_cacheLog, "WATCH disarmed (total hits so far %ld)\n", g_hitTotal);
    }
}

// v1.7: what a CACHED build would have done this frame, and whether it would have been right.
static void FollowStartSamples(void)            // v1.7.3: right after the walk
{
    for (int k = 0; k < g_ssN && g_ssLogged < 60; k++, g_ssLogged++) {
        const StartSampleRec& s = g_ss[k];
        bool active = false;
        for (size_t j = 0; j < g_actual.size(); j++) if (g_actual[j] == s.node) { active = true; break; }
        Log(g_cacheLog, "START-NOT-CACHED frame %lu %s node %08lX caller %08lX: in last tree %s; after next walk: did work %s, link %08lX flags %08lX parent %08lX owner %08lX\n",
            s.frame, CHG[s.hook].name, s.node, s.caller, s.inTree ? "yes" : "no", active ? "yes" : "no",
            RD(s.node + 0x258), RD(s.node + 0x1F4), RD(s.node + 0x18), RD(s.node + 0x1C));
    }
    g_ssN = 0;
}

// ===========================================================================
// v1.8: sampling profiler (helper thread). While the game thread is suspended the sampler
// only reads its registers and stack words; counting happens after it has been resumed.
// ===========================================================================
static int  g_profile = 1;
static int  g_profTop = 5000;                     // v1.11.2: addresses written per table and window
static int  g_profEvery = 30;                    // v1.11.1: seconds per profile window (then reset)
static FILE* g_profLog;
static void LogModules(FILE* f);
#define PROF_BITS 16
#define PROF_SIZE (1u << PROF_BITS)
struct ProfTab { DWORD key[PROF_SIZE]; DWORD all[PROF_SIZE]; DWORD walk[PROF_SIZE]; DWORD used; };
static ProfTab g_pEip, g_pRet1, g_pRet2, g_pXcall;   // v1.13: xcall
static inline bool AfterCall(DWORD v)            // v1.13: v follows a call instruction in X3TC.exe
{
    const BYTE* p = (const BYTE*)v;
    return p[-5] == 0xE8 || (p[-6] == 0xFF && p[-5] == 0x15)
        || (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0)
        || (p[-3] == 0xFF && (p[-2] & 0xF8) == 0x50 && p[-2] != 0x54)
        || (p[-6] == 0xFF && (p[-5] & 0xF8) == 0x90 && p[-5] != 0x94);
}
static volatile LONG g_profSamples, g_profWalk, g_profFails;
// Profiler table insert: counts one sample for address k (all samples, and those inside the walk).
static void ProfAdd(ProfTab& t, DWORD k, bool inWalk)
{
    if (!k) return;
    DWORD h = ((k >> 2) * 2654435761u) >> (32 - PROF_BITS);
    for (DWORD probes = 0; probes < PROF_SIZE; probes++) {
        if (t.key[h] == k) { t.all[h]++; if (inWalk) t.walk[h]++; return; }
        if (t.key[h] == 0) {
            if (t.used > PROF_SIZE * 3 / 4) return;            // full: drop (rare addresses)
            t.key[h] = k; t.all[h] = 1; t.walk[h] = inWalk ? 1 : 0; t.used++; return;
        }
        h = (h + 1) & (PROF_SIZE - 1);
    }
}
// Writes one profiler table, most-sampled addresses first, up to ProfileTop entries.
static void ProfDump(const char* name, ProfTab& t, double secs)
{
    std::vector<DWORD> idx;
    for (DWORD i = 0; i < PROF_SIZE; i++) if (t.key[i]) idx.push_back(i);
    std::sort(idx.begin(), idx.end(), [&t](DWORD a, DWORD b) { return t.walk[a] + t.all[a] > t.walk[b] + t.all[b]; });
    fprintf(g_profLog, "# %.0f s %s: %u distinct addresses\n", secs, name, (unsigned)idx.size());
    for (size_t i = 0; i < idx.size() && i < (size_t)g_profTop; i++)   // v1.11.2: was 600
        fprintf(g_profLog, "%s,%08lX,%lu,%lu\n", name, t.key[idx[i]], t.all[idx[i]], t.walk[idx[i]]);
    fflush(g_profLog);
}
// Sampling profiler thread (Profile=1): about every 1-2 ms suspends the game thread, records
// EIP and two return addresses (EBP chain, SEH-guarded), resumes it, and writes the tables
// every ProfileEvery seconds. Its shares are a guide; timers are the measure.
static DWORD WINAPI ProfThread(LPVOID)
{
    timeBeginPeriod(1);
    ULONGLONG lastDump = GetTickCount64();
    for (;;) {
        Sleep(1);
        if (!g_mainThread) continue;
        bool inWalk = g_inWalk != 0;
        DWORD eip = 0, r1 = 0, r2 = 0, xc = 0;
        if (SuspendThread(g_mainThread) == (DWORD)-1) { g_profFails++; continue; }
        CONTEXT c; c.ContextFlags = CONTEXT_CONTROL;
        if (GetThreadContext(g_mainThread, &c)) {
            eip = c.Eip;
            __try {                                             // EBP chain: two return addresses
                const DWORD* fp = (const DWORD*)c.Ebp;
                if (fp) { r1 = fp[1]; const DWORD* fp2 = (const DWORD*)fp[0]; if (fp2) r2 = fp2[1]; }
            } __except (EXCEPTION_EXECUTE_HANDLER) { r1 = r2 = 0; }
            if (eip < 0x00401000 || eip >= 0x00532000) {                // v1.13: outside the game: which game call led here
                __try {
                    const DWORD* sp = (const DWORD*)c.Esp;
                    for (int i = 0; i < 128; i++) {
                        DWORD v = sp[i];
                        if (v >= 0x00401006 && v < 0x00532000 && AfterCall(v)) { xc = v; break; }
                    }
                } __except (EXCEPTION_EXECUTE_HANDLER) { xc = 0; }
            }
        }
        inWalk = inWalk && g_inWalk != 0;
        ResumeThread(g_mainThread);
        if (!eip) { g_profFails++; continue; }
        g_profSamples++; if (inWalk) g_profWalk++;
        ProfAdd(g_pEip, eip, inWalk); ProfAdd(g_pRet1, r1, inWalk); ProfAdd(g_pRet2, r2, inWalk);
        if (xc) ProfAdd(g_pXcall, xc, inWalk);
        ULONGLONG now = GetTickCount64();
        if (now - lastDump >= (ULONGLONG)g_profEvery * 1000 && g_profLog) {
            double from = lastDump > g_startTick ? (lastDump - g_startTick) / 1000.0 : 0.0;   // v1.11.1; v1.11.2: no underflow
            lastDump = now;
            double secs = (now - g_startTick) / 1000.0;
            fprintf(g_profLog, "# window %.1f-%.1f s: samples %ld, in walk %ld, failed %ld, walk mode %s\n",
                    from, secs, g_profSamples, g_profWalk, g_profFails, MODE_NAMES[g_frameMode]);
            ProfDump("eip", g_pEip, secs); ProfDump("ret1", g_pRet1, secs); ProfDump("ret2", g_pRet2, secs);
            ProfDump("xcall", g_pXcall, secs);
            static bool modsLogged; if (!modsLogged) { modsLogged = true; LogModules(g_profLog); }
            memset(&g_pEip, 0, sizeof(g_pEip)); memset(&g_pRet1, 0, sizeof(g_pRet1)); memset(&g_pRet2, 0, sizeof(g_pRet2)); memset(&g_pXcall, 0, sizeof(g_pXcall));
            g_profSamples = g_profWalk = g_profFails = 0;
        }
    }
    return 0;                                               // not reached (build fix: C4716)
}

// v1.7.5: what the cached walk (per root) would have done this full frame with the old cache.
// Returns the index in g_actual of the first uncovered node, or -1 if correct.
static bool g_simFallback;                       // the cached walk would have switched to full walking
static long SimulateCached(void)
{
    size_t k = 0;
    g_simFallback = false;
    for (size_t q = 0; q < g_frameRoots.size(); q++) {
        const RootRec& L = g_frameRoots[q];
        if (g_resumeIdx >= 0 && (DWORD)g_resumeIdx <= L.b) return -1;      // already resumed: full from here
        if (!L.rel) {                                                       // root unknown to the cache
            if (L.e > L.b) return (long)L.b;                                // ...but it did work: missed
            continue;
        }
        if (k >= g_croots.size() || g_croots[k].root != L.root) { g_simFallback = true; return -1; }   // root order changed
        const RootRec& C = g_croots[k++];
        DWORD lim = (g_resumeIdx >= 0 && (DWORD)g_resumeIdx < L.e) ? (DWORD)g_resumeIdx : L.e;
        DWORD j = C.b;
        for (DWORD i = L.b; i < lim; i++) {
            DWORD a = g_actual[i];
            while (j < C.e && g_cache[j] != a) j++;
            if (j == C.e) return (long)i;
            j++;
        }
        if (lim < L.e) return -1;                                          // resumed inside this root
    }
    if (k != g_croots.size()) g_simFallback = true;                        // expected roots not seen
    return -1;
}

// After a full walk in REPLACEMENT (census on): compares what actually did work with the
// current cache and with what a cached walk would have done; counts covered / uncovered frames,
// logs details, rebuilds the cache from this walk, and arms the writer trace on a problem.
static void CensusCheck(DWORD dirtyMask, DWORD calledMask, bool safety)
{
    FollowStartSamples();
    g_cenFrames++; g_totFrames++;
    g_cenActualSum += g_actual.size();
    if (g_frameFallback) { InvalidateCache(); g_cenSkipped++; return; }
    if (!g_cacheValid || dirtyMask) {            // full walk frame: rebuild from it
        if (dirtyMask == SHADOW_BIT && g_cacheValid) {   // v1.10: creations were the only reason: would the cache have been right?
            long si = SimulateCached();
            if (si < 0 && !g_simFallback) { g_shadowOkWin++; g_totShadowOk++; }
            else if (si < 0) { g_shadowFbWin++; g_totShadowFb++; }
            else {
                g_shadowBadWin++; g_totShadowBad++;
                if (g_shadowDetails < 50) {
                    g_shadowDetails++;
                    DWORD nd = g_actual[si];
                    Log(g_cacheLog, "SHADOW-MISS frame %lu: creation-only frame, did-work #%ld of %u not in cache: node %08lX link %08lX flags %08lX parent %08lX\n",
                        g_frameNo, si, (unsigned)g_actual.size(), nd, RD(nd + 0x258), RD(nd + 0x1F4), RD(nd + 0x18));
                }
            }
        }
        for (int k = 0; k < NUM_CHG; k++) if (dirtyMask & (1u << k)) g_chgDirtyFrames[k]++;
        g_cenRebuilds++; g_totRebuilds++;
        RebuildCache();
        g_cenCacheSum += g_cache.size();
        return;
    }
    g_cenCacheSum += g_cache.size();
    if (safety) { g_safetyChecks++; g_totSafety++; }
    long i = SimulateCached();
    if (i < 0) {
        if (g_resumeIdx >= 0) { g_cenResumes++; g_totResumes++; }
        else if (g_simFallback) { g_cfRootFallbacks++; g_totCfFallbacks++; }
        else { g_cenHits++; g_totHits++; }
        if (g_simFallback) g_forceDirty = 1;      // as CACHED would: rebuild on the next frame
        if (safety) RebuildCache();               // safety frame: refresh the cache from this full walk
        return;
    }
    // UNCOVERED: the rules said "no change", but a node that did work would have been missed.
    g_cenUncovered++; g_totUncovered++;
    if (safety) {
        g_safetyFails++; g_totSafetyFails++;
        g_cacheBroken = true;
        Log(g_cacheLog, "CACHE OFF frame %lu: safety check found a node the cache would have missed\n", g_frameNo);
        Announce("Cache off. Safety check failed.", MODE_REPLACEMENT);
    }
    if (g_cacheDetails < g_maxCacheDetails) {
        g_cacheDetails++;
        size_t n = g_cache.size();
        DWORD nd = g_actual[i];
        long pos = -1;
        for (size_t k = 0; k < n; k++) if (g_cache[k] == nd) { pos = (long)k; break; }
        char names[400]; HookNames(calledMask, names, sizeof(names));
        Log(g_cacheLog, "UNCOVERED frame %lu%s: did-work #%ld of %u not covered by cache (%u): node %08lX link %08lX flags %08lX parent %08lX owner %08lX, in cache at %ld (%s); hooks called since last walk: %s\n",
            g_frameNo, safety ? " (safety check)" : "", i, (unsigned)g_actual.size(), (unsigned)n,
            nd, RD(nd + 0x258), RD(nd + 0x1F4), RD(nd + 0x18), RD(nd + 0x1C), pos,
            pos < 0 ? "missing" : "out of order", names);
        for (long k = i - 3; k <= i + 3; k++)
            if (k >= 0 && k < (long)g_actual.size())
                Log(g_cacheLog, "   actual[%ld] %08lX parent %08lX owner %08lX\n", k, g_actual[k], RD(g_actual[k] + 0x18), RD(g_actual[k] + 0x1C));
    }
    if (i > 0) WatchSwap(g_actual[i], g_actual[i - 1]);
    RebuildCache();
}

// Writes the session totals of the cache, change hooks and walk features to the cache log.
static void DumpHooks(double secs)
{
    if (!g_chgOk) return;
    Log(g_cacheLog, "# %.0f s: census frames %I64u, cache usable %I64u, resumed %I64u, rebuilt %I64u, UNCOVERED %I64u, "
                    "stack checks %I64u, STACK MISMATCHES %I64u, PARENT MISMATCHES %I64u, relevant-set overflows %lu (pending %u)\n",
        secs, g_totFrames, g_totHits, g_totResumes, g_totRebuilds, g_totUncovered, g_totStackChecks, g_totStackMismatches,
        g_totParentMismatches, g_relOverflows, (unsigned)g_pendList.size());
    Log(g_cacheLog, "#   CACHED: frames %I64u, root-order fallbacks %I64u, resumes %I64u, safety checks %I64u, SAFETY FAILURES %I64u%s\n",
        g_totCf, g_totCfFallbacks, g_totCfResumes, g_totSafety, g_totSafetyFails, g_cacheBroken ? " (CACHE OFF)" : "");
    Log(g_cacheLog, "#   root check (v1.8.1): expected root %I64u, filter says idle %I64u, filter hit %I64u (false hits %I64u)\n",
        g_totRootDirect, g_totFiltSkip, g_totFiltPass, g_totFiltFalse);
    Log(g_cacheLog, "#   key search (v1.9): calls %I64u, hint used %I64u, searched %I64u, compare checks %I64u, KEY MISMATCHES %I64u\n",
        g_totKsCalls, g_totKsHit, g_totKsMiss, g_totKsCmp, g_totKsCmpBad);
    Log(g_cacheLog, "#   ms event loop (v1.9.4): increments %I64u, milliseconds skipped %I64u\n", g_totMsSteps, g_totMsSkipped);
    Log(g_cacheLog, "#   new nodes (v1.10): %I64u; frames with an active new node %I64u, creation-only frames %I64u; shadow ok %I64u, SHADOW BAD %I64u, shadow fallback %I64u\n",
        g_totNew, g_totNewActive, g_totCreateOnly, g_totShadowOk, g_totShadowBad, g_totShadowFb);
    Log(g_cacheLog, "#   ListSort: relevant order changed %I64u, unchanged %I64u; StartAnim: new active %I64u (in tree %I64u, not in tree %I64u), "
                    "already cached %I64u, stopped at once %I64u; pending set %lu%s\n",
        g_sortChanged, g_sortSame, g_startNew, g_startInTree, g_startOffTree, g_startCached, g_startStopped,
        g_pend.count, g_pendAll ? " (overflow: all attach/detach dirty)" : "");           // v1.7.3/v1.7.4
    Log(g_cacheLog, "#   hook            address        calls  during walk  dirty frames    relevant  not relevant  last caller  rule\n");
    for (int i = 0; i < NUM_CHG; i++)
        Log(g_cacheLog, "#   %-15s %08lX  %10lu  %11I64u  %12I64u  %10I64u  %12I64u     %08lX  %s\n", CHG[i].name, CHG[i].addr,
            g_chgCalls[i], g_chgDuringWalk[i], g_chgDirtyFrames[i], g_chgRelevant[i], g_chgIrrelevant[i],
            g_chgCaller[i], RULE_NAMES[CHG[i].rule]);
}

// v1.9.2: engine's live scene-node count (registry [[0x60464C]+0xC], count at +0xC); -1 if unreadable
static long LiveNodeCount(void)
{
    long r = -1;
    __try {
        DWORD mgr = *(volatile DWORD*)0x0060464C;
        if (mgr) {
            DWORD reg = *(volatile DWORD*)(mgr + 0xC);
            if (reg) r = (long)*(volatile DWORD*)(reg + 0xC);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    return r;
}
// v1.11: frame timing (Present wrapper, frame interval, main-thread / process CPU, core class)
#define ADDR_PRESENT 0x004DA500
static const BYTE SIG_PRESENT[10] = { 0xA1, 0x34, 0x4C, 0x60, 0x00, 0x8B, 0x48, 0x18, 0x8B, 0x01 };   // mov eax,[604C34] / mov ecx,[eax+18] / mov eax,[ecx]
typedef void (__cdecl *PresentFn)(void);
static int   g_frameTiming = 1;                 // ini FrameTiming
static bool  g_presOk;                          // hook installed
static DWORD g_trampPresent;
static DWORD g_presWin, g_presOther, g_ecoreWin;  // Presents this window (main thread), from other threads, on a lower-class core
static double g_presMsSum, g_presMsMax, g_frameMsSum, g_frameMsMax;
static DWORD g_frameIntervals;
static LONGLONG g_lastPresentQpc;
static LARGE_INTEGER g_winQpc;                  // window start (QPC)
static ULONG64 g_winCycles;                     // main-thread cycles at window start
static ULONGLONG g_winThread100ns, g_winProc100ns;
static bool  g_cpuBase;                         // window baselines taken
static BYTE  g_cpuClass[64];                    // efficiency class per logical processor (group 0)
static BYTE  g_cpuClassMax;
static bool  g_hybrid;
static ULONGLONG g_totPresents, g_totEcore;

static ULONGLONG FtTo100ns(const FILETIME& f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }
static void CpuNow(ULONG64* cyc, ULONGLONG* thr, ULONGLONG* proc)   // main thread only
{
    FILETIME c, e, k, u;
    *cyc = 0; QueryThreadCycleTime(GetCurrentThread(), cyc);
    *thr = GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u) ? FtTo100ns(k) + FtTo100ns(u) : 0;
    *proc = GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u) ? FtTo100ns(k) + FtTo100ns(u) : 0;
}

// v1.13: collision pass measurement (0x45DC90) and D3DX import counts
#define ADDR_COLLIDE      0x0045DC90
#define SITE_COLLIDE_CALL 0x0043AF6F
#define ADDR_PAIRNEXT     0x0045E9D0
static const BYTE SIG_COLLIDE[12]  = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x74, 0x8B, 0x55, 0x08 };
static const BYTE SIG_PAIRNEXT[13] = { 0x8B, 0x74, 0x24, 0x3C, 0x83, 0x3E, 0x00, 0x89, 0x74, 0x24, 0x14, 0x0F, 0x85 };
static int   g_collideMeasure = 1, g_d3dxCount = 1;
static bool  g_colOk;
static DWORD g_backPair = 0x0045E9D7;
static DWORD g_colPairs;                         // game thread only
static DWORD g_colCallsWin, g_colPairsWin, g_colObjSamples, g_colObjSum, g_colObjMax, g_colCallNo;
static double g_colMsSum, g_colMsMax;
static DWORD g_colClassMax[32];                  // per 10 s (collide log)
static ULONGLONG g_colLastLog;
static FILE* g_colLog;
typedef void (__stdcall *CollideFn)(DWORD);
// Counts the objects in the collision pass's 32 lists (and keeps each list's maximum for the
// 10 s collide log). SEH-guarded; returns 0 if a list cannot be read.
static DWORD CountColObjects(DWORD obj)
{
    DWORD total = 0;
    __try {
        DWORD tab = RD(obj + 0x50);
        for (int c = 0; c < 32; c++) {
            DWORD n = RD(tab + c * 0xC), k = 0;
            while (n && RD(n) != 0 && k < 200000) { k++; n = RD(n); }
            total += k;
            if (k > g_colClassMax[c]) g_colClassMax[c] = k;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    return total;
}
// v1.14: shadow pair filter
#define ADDR_PAIRSTART 0x0045DE54
#define ADDR_GENPASS   0x0045D250
static const BYTE SIG_PAIRSTART[11] = { 0xF7, 0x46, 0x40, 0x04, 0x04, 0x20, 0x08, 0x8B, 0x56, 0x04, 0x8B };
static const BYTE SIG_GENPASS[7]    = { 0x55, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10 };
static DWORD g_backPairStart = 0x0045DE5B, g_backGenPass = 0x0045D257;
static int   g_colShadowEvery = 8;
static BYTE  g_colShadowOn, g_curPredReject;
static DWORD g_colModelUnsafeWin, g_colGenPassWin;          // touched from the asm stubs
static DWORD g_spPairsWin, g_spGeoWin, g_spFlagWin, g_spNoPredWin, g_spStaleUnsafeWin, g_spStaleDiffWin, g_spUnknownWin, g_spCallsWin;
static double g_spMsSum;
static ULONGLONG g_totModelUnsafe, g_totStaleUnsafe;
struct ColSnap { DWORD obj; int x, y, z, r; WORD type, sub; DWORD f40, f44; };
#define COLSNAP_BITS 14
#define COLSNAP_SIZE (1u << COLSNAP_BITS)
static ColSnap g_snap[COLSNAP_SIZE], g_snap1[COLSNAP_SIZE];     // v1.14.1: g_snap1 = copy with the refresh rule
static DWORD g_snapGen[COLSNAP_SIZE], g_snapGen1[COLSNAP_SIZE], g_snapCurGen;
static DWORD g_touchGen[COLSNAP_SIZE], g_touchKey[COLSNAP_SIZE];            // v1.14.1: objects in a non-reject pair this pass
static DWORD g_lastA, g_lastB; static bool g_lastRefresh;
static DWORD g_spUnsafe1Win, g_spDetails; static ULONGLONG g_totUnsafe1;
static inline DWORD SnapHash(DWORD o) { return ((o >> 3) * 2654435761u) >> (32 - COLSNAP_BITS); }
// Snapshot table lookup by object address (generation-tagged open addressing).
static const ColSnap* SnapFindIn(const ColSnap* tab, const DWORD* gen, DWORD o)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (gen[h] != g_snapCurGen) return NULL;
        if (tab[h].obj == o) return &tab[h];
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
    return NULL;
}
static const ColSnap* SnapFind(DWORD o) { return SnapFindIn(g_snap, g_snapGen, o); }
// Snapshot table insert / overwrite for one object's values.
static void SnapPutIn(ColSnap* tab, DWORD* gen, const ColSnap& v)
{
    DWORD h = SnapHash(v.obj);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (gen[h] != g_snapCurGen) { gen[h] = g_snapCurGen; tab[h] = v; return; }
        if (tab[h].obj == v.obj) { tab[h] = v; return; }
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
}
// Marks an object as part of a non-reject pair earlier in this pass (stale-report details).
static void TouchMark(DWORD o)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (g_touchGen[h] != g_snapCurGen) { g_touchGen[h] = g_snapCurGen; g_touchKey[h] = o; return; }
        if (g_touchKey[h] == o) return;
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
}
// Was the object part of a non-reject pair earlier in this pass?
static bool Touched(DWORD o)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (g_touchGen[h] != g_snapCurGen) return false;
        if (g_touchKey[h] == o) return true;
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
    return false;
}
static bool ReadObj(DWORD o, ColSnap* s)        // live values (SEH-guarded)
{
    __try {
        s->obj = o; s->f40 = RD(o + 0x40); s->f44 = RD(o + 0x44);
        s->type = *(volatile WORD*)(o + 0x48); s->sub = *(volatile WORD*)(o + 0x4A);
        s->r = (int)RD(o + 0xA4);
        // v1.14.2: positions are read even for flagged objects. 1.14 / 1.14.1 set them to 0, but the
        // game keeps testing an outer object that was destroyed earlier in the same pass (after a
        // handler it only leaves the current class list, 0x45E0E2 -> 0x45E9E1), reading its real
        // position; the zeros made those pairs look "changed" (all 11 1.14.1 stale reports).
        DWORD p = RD(o + 0x70);
        s->x = (int)RD(p + 0x30); s->y = (int)RD(p + 0x34); s->z = (int)RD(p + 0x38);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void SnapPut(const ColSnap& v) { SnapPutIn(g_snap, g_snapGen, v); SnapPutIn(g_snap1, g_snapGen1, v); }
// Shadow passes: copies flags, type, radius and position of every object in the 32 lists at
// the start of the pass, so predictions from the copy can be compared with live values.
static void SnapTake(DWORD obj)
{
    g_snapCurGen++; g_lastRefresh = false;
    __try {
        DWORD tab = RD(obj + 0x50);
        for (int c = 0; c < 32; c++) {
            DWORD n = RD(tab + c * 0xC), k = 0;
            while (n && RD(n) != 0 && k < 200000 && k < COLSNAP_SIZE / 2) {
                ColSnap v;
                if (ReadObj(n, &v)) SnapPut(v);
                k++; n = RD(n);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { }
}
// v1.15: compact per-list copy for skipping
struct ColRec { ColSnap v; };
static std::vector<ColSnap> g_arr[32];
static DWORD g_idxKey[COLSNAP_SIZE], g_idxVal[COLSNAP_SIZE], g_idxGen[COLSNAP_SIZE];   // obj -> (list << 24) | index
static int   g_colMode = 2;                    // 0 off, 1 shadow, 2 on
static int   g_colABSecs = 0;                  // v1.15.2: automatic on <-> off period (0 = never)
static int   g_colSkipMin = 500;               // v1.15.3: skip only when the last object count was at least this
static DWORD g_colLastObjs;                    // v1.15.3: last known number of objects in the 32 lists
static BYTE  g_colSkipOn;
static DWORD g_backLoopEnd = 0x0045E9E1;
static DWORD g_skLastA, g_skLastB; static bool g_skRefresh;
static DWORD g_skCallsWin, g_skSkippedWin, g_skHandedWin, g_skResyncWin, g_skLiveWin, g_skEndWin;
static double g_skMsSum;
// Index from object address to its position in the per-pass copy (list << 24 | index).
static void IdxPut(DWORD o, DWORD v)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (g_idxGen[h] != g_snapCurGen) { g_idxGen[h] = g_snapCurGen; g_idxKey[h] = o; g_idxVal[h] = v; return; }
        if (g_idxKey[h] == o) { g_idxVal[h] = v; return; }
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
}
// Returns the copy record of an object, or NULL if the object was not in the copy.
static ColSnap* IdxFind(DWORD o)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (g_idxGen[h] != g_snapCurGen) return NULL;
        if (g_idxKey[h] == o) { DWORD v = g_idxVal[h]; return &g_arr[v >> 24][v & 0xFFFFFF]; }
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
    return NULL;
}
struct CRec { int x, y, z, r; DWORD kind; };   // v1.17.3: kind bits 0-1: 0 type0, 1 special, 2 type7, 3 generic; bit 7: rejected by flags
static std::vector<CRec> g_cmp[32];
static __forceinline void MakeCRec(const ColSnap& v, CRec* c)
{
    c->x = v.x; c->y = v.y; c->z = v.z; c->r = v.r;
    DWORD k = v.type == 0 ? 0 : (v.type == 4 || (v.type == 0x14 && v.sub == 0x5C)) ? 1 : v.type == 7 ? 2 : 3;
    // Same flag test as PredictPairI: such an object is rejected by flags whatever its position.
    if ((v.f40 & 0x8200404) || (v.f44 & 0x20000)) k |= 0x80;
    c->kind = k;
}
static void ArrTake(DWORD obj)                 // after SnapTake (same generation)
{
    for (int c = 0; c < 32; c++) g_arr[c].clear();
    __try {
        DWORD tab = RD(obj + 0x50);
        for (int c = 0; c < 32; c++) {
            DWORD n = RD(tab + c * 0xC), k = 0;
            while (n && RD(n) != 0 && k < 200000 && k < COLSNAP_SIZE / 2) {
                ColSnap v;
                if (ReadObj(n, &v)) { g_arr[c].push_back(v); }
                k++; n = RD(n);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { }
    for (int c = 0; c < 32; c++) {
        g_cmp[c].resize(g_arr[c].size());
        for (size_t j = 0; j < g_arr[c].size(); j++) { IdxPut(g_arr[c][j].obj, ((DWORD)c << 24) | (DWORD)j); MakeCRec(g_arr[c][j], &g_cmp[c][j]); }
    }
    g_skRefresh = false;
}
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b);
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Re-reads one object's live values into its copy record (after the game handled its pair).
static void SkRefreshObj(DWORD o)
{
    DWORD l, j;
    if (IdxFindPos(o, &l, &j) && l < 32) { ColSnap v; if (ReadObj(o, &v)) { g_arr[l][j] = v; MakeCRec(v, &g_cmp[l][j]); } }
}
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j)
{
    DWORD h = SnapHash(o);
    for (DWORD i = 0; i < COLSNAP_SIZE; i++) {
        if (g_idxGen[h] != g_snapCurGen) return false;
        if (g_idxKey[h] == o) { *list = g_idxVal[h] >> 24; *j = g_idxVal[h] & 0xFFFFFF; return true; }
        h = (h + 1) & (COLSNAP_SIZE - 1);
    }
    return false;
}
// Returns the first object, from cur on along the live list, whose pair with outer the game must
// look at; or the list's end marker (an object whose next pointer is 0).
static DWORD g_skHandList = 0xFFFFFFFF, g_skHandIdx;   // v1.17.1 last handed position (copy list / index)
static DWORD SkipFromLive(DWORD outer, DWORD cur)   // v1.15.1 live walk (1.17: fallback)
{
    if (g_skRefresh) { SkRefreshObj(g_skLastA); SkRefreshObj(g_skLastB); g_skRefresh = false; }
    DWORD result = cur;
    __try {
        ColSnap la; const ColSnap* a = IdxFind(outer);
        if (!a) { if (!ReadObj(outer, &la)) goto handover; a = &la; g_skLiveWin++; }
        DWORD list = 0xFFFFFFFF, j = 0;
        if (!IdxFindPos(cur, &list, &j)) list = 0xFFFFFFFF;
        const ColSnap* base = list < 32 ? (g_arr[list].empty() ? NULL : &g_arr[list][0]) : NULL;
        DWORD size = list < 32 ? (DWORD)g_arr[list].size() : 0;
        const bool pf = g_hasSSE != 0;
        if (pf && base) for (DWORD k = j + 1; k < j + 8 && k < size; k++) _mm_prefetch((const char*)base[k].obj, _MM_HINT_T0);
        DWORD skipped = 0;
        for (DWORD guard = 0; guard < 1000000; guard++) {
            DWORD nxt = RD(cur);
            if (nxt == 0) { g_skEndWin++; g_skSkippedWin += skipped; result = cur; return result; }   // end marker
            const ColSnap* bb; ColSnap lb;
            if (base && j < size && base[j].obj == cur) {
                bb = &base[j];
                if (pf && j + 8 < size) _mm_prefetch((const char*)base[j + 8].obj, _MM_HINT_T0);
            } else {
                DWORD l2, j2;
                if (IdxFindPos(cur, &l2, &j2)) {
                    g_skResyncWin++; list = l2; j = j2;
                    base = g_arr[list].empty() ? NULL : &g_arr[list][0]; size = (DWORD)g_arr[list].size();
                    bb = &base[j];
                } else {
                    if (!ReadObj(cur, &lb)) { g_skSkippedWin += skipped; result = cur; goto handover; }
                    bb = &lb; g_skLiveWin++; base = NULL; size = 0;
                }
            }
            int pr = PredictPairI(*a, *bb);
            if (pr != 1 && pr != 2) { g_skSkippedWin += skipped; result = cur; goto handover; }
            skipped++;
            cur = nxt; j++;
        }
        g_skSkippedWin += skipped;
        result = cur;
    } __except (EXCEPTION_EXECUTE_HANDLER) { result = cur; }
handover:
    g_skHandedWin++;
    g_skLastA = outer; g_skLastB = result; g_skRefresh = true;
    g_skHandList = 0xFFFFFFFF;
    return result;
}
// v1.17: trusted-order skipping (v1.17.1: cheaper hand-offs)
static DWORD g_skTrustWin, g_skFallbackWin, g_skFallPrevWin, g_skFallTailWin, g_skHashWin;
static DWORD g_skTab, g_skTail[32];             // list headers' tail-pred at the copy
static DWORD g_skHead[32];                      // v1.17.1: first object of each copied list
static DWORD g_skOuterObj, g_skOuterList, g_skOuterIdx; static ColSnap* g_skOuterRec;   // v1.17.1 outer cache
static ColSnap* g_skRefA; static ColSnap* g_skRefB;                                     // v1.17.1 records to refresh
static DWORD g_skRefAL, g_skRefAJ, g_skRefBL, g_skRefBJ;                                // v1.17.3 their positions
static void SkResetPass(void)
{
    g_skOuterObj = 0; g_skOuterRec = NULL; g_skHandList = 0xFFFFFFFF; g_skRefA = g_skRefB = NULL;
    for (int c = 0; c < 32; c++) g_skHead[c] = g_arr[c].empty() ? 0 : g_arr[c][0].obj;
}
static __forceinline void ReadObjRaw(DWORD o, ColSnap* s)   // no SEH: caller holds one
{
    s->obj = o; s->f40 = RD(o + 0x40); s->f44 = RD(o + 0x44);
    s->type = *(volatile WORD*)(o + 0x48); s->sub = *(volatile WORD*)(o + 0x4A);
    s->r = (int)RD(o + 0xA4);
    DWORD p = RD(o + 0x70);
    s->x = (int)RD(p + 0x30); s->y = (int)RD(p + 0x34); s->z = (int)RD(p + 0x38);
}
// Trusted-order pair skipping (1.17): called at each pair start with the outer object and the
// game's current inner object. Scans the copy's compact records from cur and returns the first
// object whose pair the game must see, or the list's end marker. Before trusting the copy it
// checks that the handed object's live prev is the copy's previous object (and, at a list's end,
// that the header's tail is unchanged); otherwise falls back to SkipFromLive. Objects of the last
// handed pair are re-read first, since the game may have changed them.
static DWORD __cdecl SkipFrom(DWORD outer, DWORD cur)
{
    DWORD result = cur;
    __try {
        if (g_skRefA) { ReadObjRaw(g_skRefA->obj, g_skRefA); MakeCRec(*g_skRefA, &g_cmp[g_skRefAL][g_skRefAJ]); g_skRefA = NULL; }   // refresh the last handed pair
        if (g_skRefB) { ReadObjRaw(g_skRefB->obj, g_skRefB); MakeCRec(*g_skRefB, &g_cmp[g_skRefBL][g_skRefBJ]); g_skRefB = NULL; }
        if (g_skRefresh) { g_skRefresh = false; SkRefreshObj(g_skLastA); SkRefreshObj(g_skLastB); }   // after a live-walk hand-off
        if (!g_skTab) { g_skFallbackWin++; return SkipFromLive(outer, cur); }
        // outer record (cached per outer)
        if (outer != g_skOuterObj) {
            g_skOuterObj = outer; g_skOuterRec = NULL;
            DWORD lo, jo;
            if (IdxFindPos(outer, &lo, &jo) && lo < 32) { g_skOuterList = lo; g_skOuterIdx = jo; g_skOuterRec = &g_arr[lo][jo]; }
            else g_skHashWin++;
        }
        if (!g_skOuterRec) { g_skFallbackWin++; g_skOuterObj = 0; return SkipFromLive(outer, cur); }
        const ColSnap* a = g_skOuterRec;
        // position of cur in the copy: successor of the last handed object, a list head, the outer's successor, else hash
        DWORD list = 0xFFFFFFFF, j = 0;
        if (g_skHandList < 32 && g_skHandIdx + 1 < g_arr[g_skHandList].size() && g_arr[g_skHandList][g_skHandIdx + 1].obj == cur) { list = g_skHandList; j = g_skHandIdx + 1; }
        else if (g_skOuterIdx + 1 < g_arr[g_skOuterList].size() && g_arr[g_skOuterList][g_skOuterIdx + 1].obj == cur) { list = g_skOuterList; j = g_skOuterIdx + 1; }
        else {
            for (DWORD c = 0; c < 32; c++) if (g_skHead[c] == cur) { list = c; j = 0; break; }
            if (list >= 32) { g_skHashWin++; if (!IdxFindPos(cur, &list, &j) || list >= 32) { g_skFallbackWin++; return SkipFromLive(outer, cur); } }
        }
        const ColSnap* base = &g_arr[list][0];
        const CRec* cb = &g_cmp[list][0];                                            // v1.17.3 compact scan
        const DWORD size = (DWORD)g_arr[list].size();
        const int ax_ = a->x, ay_ = a->y, az_ = a->z, ar_ = a->r;
        const DWORD ak = a->type == 0 ? 0 : (a->type == 4 || (a->type == 0x14 && a->sub == 0x5C)) ? 1 : a->type == 7 ? 2 : 3;
        for (DWORD k = j; k < size; k++) {
            const CRec& b = cb[k];
            if (b.kind & 0x80) continue;                                               // rejected by flags
            const int dx = (int)((DWORD)b.x - (DWORD)ax_), dy = (int)((DWORD)b.y - (DWORD)ay_), dz = (int)((DWORD)b.z - (DWORD)az_);
            if (dx == (int)0x80000000 || dy == (int)0x80000000 || dz == (int)0x80000000) goto not_certain;
            {
                const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy, adz = dz < 0 ? -dz : dz;
                const int rsum = (int)((DWORD)ar_ + (DWORD)b.r);
                const DWORD bk = b.kind & 3;
                if (ak == 0 || bk == 0) { if (adx > rsum || ady > rsum || adz > rsum) continue; goto not_certain; }
                if (ak == 1 || bk == 1) goto not_certain;
                if (rsum < 0 || rsum >= (1 << 28)) goto not_certain;
                if (ak == 2 || bk == 2) { const int t7 = 3 * rsum + 250000; if (adx > t7 || ady > t7 || adz > t7) continue; goto not_certain; }
                int m = adx > ady ? adx : ady; if (adz > m) m = adz;
                if (m < (1 << 30) && m - (m >> 22) - 2 > rsum + (rsum >> 6) + 2) continue;
            }
        not_certain:
            if (k != j) {
                if (RD(base[k].obj + 4) != base[k - 1].obj) { g_skFallPrevWin++; g_skFallbackWin++; return SkipFromLive(outer, cur); }
                g_skTrustWin += k - j; g_skSkippedWin += k - j;
            }
            g_skHandedWin++;
            g_skHandList = list; g_skHandIdx = k;
            g_skRefA = g_skOuterRec; g_skRefB = &g_arr[list][k];
            g_skRefAL = g_skOuterList; g_skRefAJ = g_skOuterIdx; g_skRefBL = list; g_skRefBJ = k;
            return base[k].obj;
        }
        DWORD hdr = g_skTab + list * 0xC, endMarker = hdr + 4;                       // end of the copy's list
        if (!size || RD(hdr + 8) != g_skTail[list] || RD(base[size - 1].obj) != endMarker) { g_skFallTailWin++; g_skFallbackWin++; return SkipFromLive(outer, cur); }
        g_skTrustWin += size - j; g_skSkippedWin += size - j; g_skEndWin++;
        return endMarker;
    } __except (EXCEPTION_EXECUTE_HANDLER) { result = cur; g_skOuterObj = 0; g_skRefA = g_skRefB = NULL; }
    g_skHandedWin++;
    g_skLastA = outer; g_skLastB = result; g_skRefresh = true;
    return result;
}
static __forceinline int Abs32(int a, int b, bool* edge)   // the game's |a-b| on 32-bit wrapped values
{
    int d = (int)((DWORD)a - (DWORD)b);
    if (d == (int)0x80000000) { *edge = true; return d; }
    return d < 0 ? -d : d;
}
// 1 = certainly a plain reject (geometry), 2 = rejected by flags, 0 = not certain, -1 = no prediction (special types)
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b)
{
    // Flags the game checks on the inner object before any geometry: 0x8200404 in +0x40 or
    // 0x20000 in +0x44 means the pair is never tested (the game's own test at 0x45DE54).
    if ((b.f40 & 0x8200404) || (b.f44 & 0x20000)) return 2;
    int rsum = (int)((DWORD)a.r + (DWORD)b.r);
    bool edge = false;
    int ax = Abs32(b.x, a.x, &edge), ay = Abs32(b.y, a.y, &edge), az = Abs32(b.z, a.z, &edge);
    if (edge) return 0;
    int m = ax > ay ? ax : ay; if (az > m) m = az;
    if (a.type == 0 || b.type == 0) return (ax > rsum || ay > rsum || az > rsum) ? 1 : 0;
    if (a.type == 4 || b.type == 4) return -1;
    if ((a.type == 0x14 && a.sub == 0x5C) || (b.type == 0x14 && b.sub == 0x5C)) return -1;
    if (a.type == 7 || b.type == 7) {
        int t7 = (int)(DWORD)(((__int64)rsum * 0x30000 + 0x8000) >> 16);
        t7 = (int)((DWORD)t7 + 0x3D090);
        return (ax > t7 || ay > t7 || az > t7) ? 1 : 0;
    }
    if (m >= (1 << 30)) return 0;                // keep clear of the float-to-int overflow
    int t = (int)(DWORD)(((__int64)rsum * 0x1028F + 0x8000) >> 16);
    __int64 low = (__int64)m - (m >> 22) - 2;    // a safe lower bound for the game's distance
    return low > (__int64)t ? 1 : 0;
}
static int PredictPair(const ColSnap& a, const ColSnap& b) { return PredictPairI(a, b); }
// Writes a detailed line for a shadow disagreement between the copy and live values.
static void LogStale(const char* kind, const ColSnap& sa, const ColSnap& sb, const ColSnap& la, const ColSnap& lb, int ps, int pl)
{
    if (!g_colLog || g_spDetails >= 120) return;
    g_spDetails++;
    for (int k = 0; k < 2; k++) {
        const ColSnap& s = k ? sb : sa; const ColSnap& l = k ? lb : la;
        bool moved = s.x != l.x || s.y != l.y || s.z != l.z, other = s.r != l.r || s.f40 != l.f40 || s.f44 != l.f44 || s.type != l.type;
        fprintf(g_colLog, "%s frame %lu pred copy %d live %d %s obj %08lX type %u sub %u r %d->%d f40 %08lX->%08lX f44 %08lX->%08lX pos %d,%d,%d -> %d,%d,%d (d %d,%d,%d)%s%s%s\n",
            kind, g_frameNo, ps, pl, k ? "inner" : "outer", l.obj, l.type, l.sub, s.r, l.r, s.f40, l.f40, s.f44, l.f44,
            s.x, s.y, s.z, l.x, l.y, l.z, l.x - s.x, l.y - s.y, l.z - s.z,
            moved ? " MOVED" : "", other ? " CHANGED" : "", Touched(l.obj) ? " touched-earlier" : "");
    }
    fflush(g_colLog);
}
// v1.16: order check (shadow passes; arrays from ArrTake at the pass start)
static DWORD g_ocOuter, g_ocList, g_ocNext; static bool g_ocValid;
static DWORD g_colTab;                           // v1.16.1: list header table of the current pass
static DWORD g_copyHead[32], g_copyTail[32];      // v1.16.1: headers when the copy was taken
static DWORD g_ocLoopsWin, g_ocMatchWin, g_ocNewTailWin, g_ocNewMidWin, g_ocAheadWin, g_ocBehindWin, g_ocOtherWin, g_ocStartMissWin;
static DWORD g_ocDetails, g_ocPairNo;
static ULONGLONG g_totOcMismatch;
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Writes one ORDER detail line (order shadow, 1.16): the expected and actual position of the
// inner object, its neighbours and the list header now and at copy time. Per-kind line limits.
static void OcLog(const char* kind, DWORD list, DWORD expIdx, DWORD gotIdx, DWORD size, DWORD outer, DWORD inner)
{
    static DWORD tailLines;                                                       // v1.16.2: per-kind limits
    if (!g_colLog) return;
    if (kind[0] == 'N' && kind[4] == 'A') { if (tailLines >= 20) return; tailLines++; }   // "NEW-AT-TAIL"
    else { if (g_ocDetails >= 150) return; g_ocDetails++; }
    DWORD lo = 99, jo = 0; if (!IdxFindPos(outer, &lo, &jo)) { lo = 99; jo = 0; }
    DWORD prv = 0, nxt = 0, head = 0, tail = 0;
    __try {
        prv = RD(inner + 4); nxt = RD(inner);
        if (list < 32 && g_colTab) { head = RD(g_colTab + list * 0xC); tail = RD(g_colTab + list * 0xC + 8); }
    } __except (EXCEPTION_EXECUTE_HANDLER) { }
    DWORD lp = 99, jp = 0, ln = 99, jn = 0;
    if (!IdxFindPos(prv, &lp, &jp)) { lp = 99; jp = 0; }
    if (!IdxFindPos(nxt, &ln, &jn)) { ln = 99; jn = 0; }
    DWORD endMarker = list < 32 && g_colTab ? g_colTab + list * 0xC + 4 : 0;
    fprintf(g_colLog, "ORDER %s frame %lu pair %lu list %lu expected %lu got %ld size %lu | outer %08lX (list %lu idx %lu) inner %08lX"
        " | inner.prev %08lX (list %lu idx %lu)%s inner.next %08lX (list %lu idx %lu)%s"
        " | header now head %08lX tail %08lX, at copy head %08lX tail %08lX\n",
        kind, g_frameNo, g_ocPairNo, list, expIdx, (long)gotIdx, size, outer, lo, jo, inner,
        prv, lp, jp, (list < 32 && prv == g_colTab + list * 0xC) ? " (=header)" : "",
        nxt, ln, jn, nxt == endMarker ? " (=end)" : "",
        head, tail, list < 32 ? g_copyHead[list] : 0, list < 32 ? g_copyTail[list] : 0);
    fflush(g_colLog);
}
// Order shadow (1.16): is the game on the object the copy's order predicts? Classifies every
// pair as match, new at tail, new in the middle, skipped ahead, backwards or other list. This
// is the evidence (~3.1 billion checks) behind trusting the order in SkipFrom.
static void OrderCheck(DWORD outer, DWORD inner)
{
    g_ocPairNo++;
    DWORD li = 0, ji = 0, lo = 0, jo = 0;
    bool known = IdxFindPos(inner, &li, &ji);
    bool oknown = IdxFindPos(outer, &lo, &jo);
    bool newLoop = !g_ocValid || outer != g_ocOuter || (known && li != g_ocList);
    DWORD expList, expIdx;
    if (newLoop) {
        g_ocLoopsWin++;
        if (!known) { g_ocNewMidWin++; g_totOcMismatch++; OcLog("LOOP-START-NOT-IN-COPY", 99, 0, 0xFFFFFFFF, 0, outer, inner); g_ocValid = false; g_ocOuter = outer; return; }
        expList = li; expIdx = (oknown && lo == li) ? jo + 1 : 0;
        if (ji != expIdx) { g_ocStartMissWin++; g_totOcMismatch++; OcLog("LOOP-START", li, expIdx, ji, (DWORD)g_arr[li].size(), outer, inner); }
        else g_ocMatchWin++;
        g_ocOuter = outer; g_ocList = li; g_ocNext = ji + 1; g_ocValid = true;
        return;
    }
    expList = g_ocList; expIdx = g_ocNext;
    DWORD size = expList < 32 ? (DWORD)g_arr[expList].size() : 0;
    if (!known) {
        if (expIdx >= size) { g_ocNewTailWin++; OcLog("NEW-AT-TAIL", expList, expIdx, 0xFFFFFFFF, size, outer, inner); }
        else { g_ocNewMidWin++; OcLog("NEW-IN-MIDDLE", expList, expIdx, 0xFFFFFFFF, size, outer, inner); }
        g_totOcMismatch++;
        return;                                   // expected position unchanged
    }
    if (li != expList) { g_ocOtherWin++; g_totOcMismatch++; OcLog("OTHER-LIST", expList, expIdx, ji, size, outer, inner); }
    else if (ji == expIdx) g_ocMatchWin++;
    else if (ji > expIdx) { g_ocAheadWin++; g_totOcMismatch++; OcLog("SKIPPED-COPY-OBJECTS", li, expIdx, ji, size, outer, inner); }
    else { g_ocBehindWin++; g_totOcMismatch++; OcLog("BACKWARDS", li, expIdx, ji, size, outer, inner); }
    g_ocOuter = outer; g_ocList = li; g_ocNext = ji + 1; g_ocValid = true;
}
// Shadow pass, per pair: predicts the pair from live values and from both copies (plain and
// refreshed) and counts any case where a copy says "reject" while live values say the game
// may act (snap_unsafe / refresh unsafe). Also runs the order check.
static void __cdecl ColPairShadow(DWORD outer, DWORD inner)
{
    if (g_lastRefresh) {                         // v1.14.1 rule: re-read both objects of the last non-reject pair
        ColSnap v;
        if (ReadObj(g_lastA, &v)) SnapPutIn(g_snap1, g_snapGen1, v);
        if (ReadObj(g_lastB, &v)) SnapPutIn(g_snap1, g_snapGen1, v);
        g_lastRefresh = false;
    }
    OrderCheck(outer, inner);
    g_spPairsWin++;
    ColSnap la, lb;
    if (!ReadObj(outer, &la) || !ReadObj(inner, &lb)) { g_curPredReject = 0; g_spNoPredWin++; return; }
    int pl = PredictPair(la, lb);
    g_curPredReject = pl == 1;
    if (pl == 1) g_spGeoWin++; else if (pl == 2) g_spFlagWin++; else if (pl < 0) g_spNoPredWin++;
    if (pl == 0 || pl < 0) { g_lastA = outer; g_lastB = inner; g_lastRefresh = true; TouchMark(outer); TouchMark(inner); }
    const ColSnap* sa = SnapFind(outer); const ColSnap* sb = SnapFind(inner);
    if (!sa || !sb) { g_spUnknownWin++; return; }
    int ps = PredictPair(*sa, *sb);
    if ((ps == 1 || ps == 2) && pl != 1 && pl != 2) { g_spStaleUnsafeWin++; g_totStaleUnsafe++; if (g_spDetails < 40) LogStale("STALE-START", *sa, *sb, la, lb, ps, pl); }
    if (ps != pl) g_spStaleDiffWin++;
    const ColSnap* ta = SnapFindIn(g_snap1, g_snapGen1, outer); const ColSnap* tb = SnapFindIn(g_snap1, g_snapGen1, inner);
    if (ta && tb) {
        int p1 = PredictPair(*ta, *tb);
        if ((p1 == 1 || p1 == 2) && pl != 1 && pl != 2) { g_spUnsafe1Win++; g_totUnsafe1++; LogStale("STALE-REFRESHED", *ta, *tb, la, lb, p1, pl); }
    }
}
// HOOK CONTRACT  0x45DE54 (start of each pair in the collision loop), entered by a jmp.
//   In: EBX = outer object, ESI = inner object, [esp+14h] = the loop's current inner.
//   Skip pass: SkipFrom picks the next pair the game must see; ESI and [esp+14h] are set to it,
//   or execution continues at the loop end 0x45E9E1 if it is the list's end marker.
//   Shadow pass: ColPairShadow checks the pair (pushad / popad). Plain: nothing.
//   In all cases the displaced "test [esi+40h],0x8200404" is re-executed and the game continues
//   at its own next instruction (g_backPairStart) with EAX / ECX / EDX preserved.
__declspec(naked) static void Hook_PairStart(void)   // 0x45DE54: each pair (EBX outer, ESI inner)
{
    __asm {
        cmp  byte ptr [g_colSkipOn], 0
        jne  skip
        cmp  byte ptr [g_colShadowOn], 0
        je   plain
        pushad
        push esi
        push ebx
        call ColPairShadow
        add  esp, 8
        popad
    plain:
        test dword ptr [esi + 0x40], 0x8200404
        jmp  dword ptr [g_backPairStart]
    skip:
        push eax
        push ecx
        push edx
        push esi
        push ebx
        call SkipFrom
        add  esp, 8
        mov  esi, eax
        pop  edx
        pop  ecx
        pop  eax
        mov  dword ptr [esp + 0x14], esi
        cmp  dword ptr [esi], 0
        je   endlist
        test dword ptr [esi + 0x40], 0x8200404
        jmp  dword ptr [g_backPairStart]
    endlist:
        jmp  dword ptr [g_backLoopEnd]
    }
}
// HOOK CONTRACT  0x45D250 (generic accept path of the pair test), entered by a jmp.
//   Counts calls; in a shadow pass, a call for a pair we predicted as a certain reject counts as
//   model_unsafe. Re-executes the displaced prologue (push ebp / push esi / push edi /
//   mov edi,[esp+10h]) and continues in the game's code.
__declspec(naked) static void Hook_GenPass(void)     // 0x45D250: generic accept path
{
    __asm {
        inc  dword ptr [g_colGenPassWin]
        cmp  byte ptr [g_colShadowOn], 0
        je   plain
        cmp  byte ptr [g_curPredReject], 0
        je   plain
        inc  dword ptr [g_colModelUnsafeWin]
    plain:
        push ebp
        push esi
        push edi
        mov  edi, dword ptr [esp + 0x10]
        jmp  dword ptr [g_backGenPass]
    }
}

// ---- v1.18.3: shot counter (collision list 0) ----------------------------------------------
// List 0 of the collision pass is empty in calm and fills only while ships fight (1.18.2: peak
// ~826, ~110 s per battle), so it is most likely the shots in flight. Once per collision pass
// (before the game's pass) list 0 is read, its object addresses sorted and compared with the
// previous pass: addresses not seen before = new objects (shots fired), addresses gone = shots
// ended (hit or out of range); time from first to last pass seen = lifetime. New objects are
// also tallied by type (+0x48) / subtype (+0x4A) to check that they are shots. Measurement only:
// nothing in the game is changed. X3Perf-shots.log: one line per second while list 0 is in use,
// one summary line per battle (list 0 non-empty until it has been empty for 5 s), own cost logged.
// An address reused within one frame (object freed, new one put in the same memory) counts once:
// a possible small undercount, reported as such.
static bool     g_shotOn = true;
static FILE*    g_shotLog;
static DWORD    g_shCur[16384], g_shCurN;          // this pass: list-0 addresses (sorted)
static DWORD    g_shPrev[16384], g_shPrevN;        // previous pass
static double   g_shBirth[16384], g_shCurBirth[16384];   // ms of first pass seen, aligned with g_shPrev / g_shCur
static WORD     g_shType[16384];                   // type/subtype read at walk time
static WORD     g_shSub[16384];
static DWORD    g_shTruncated;
// per second
static DWORD    g_shNewS, g_shGoneS, g_shMaxS, g_shPassesS;
static double   g_shLifeSumS; static DWORD g_shLifeNS; static double g_shLifeMaxS;
static unsigned __int64 g_shTicksS;
struct ShTypeCount { DWORD key, n; };
static ShTypeCount g_shTypesS[16]; static DWORD g_shTypesN;
// per battle
static bool     g_shInBattle; static DWORD g_shBattleNo;
static double   g_shBattleStart, g_shLastNonEmpty;
static unsigned __int64 g_shBNew, g_shBGone; static DWORD g_shBPeak; static double g_shBLifeSum; static DWORD g_shBLifeN;
static ULONGLONG g_shLastLog;

static DWORD ShotWalk(DWORD obj)                   // SEH only, no C++ objects
{
    DWORD n = 0;
    __try {
        DWORD hdr = RD(obj + 0x50);                // list 0 header: {Head, 0, TailPred}
        DWORD node = RD(hdr);
        while (node && RD(node) != 0) {            // end marker = header+4 (next == 0)
            if (n >= 16384) { g_shTruncated++; break; }
            g_shCur[n] = node;
            g_shType[n] = *(volatile WORD*)(node + 0x48);
            g_shSub[n]  = *(volatile WORD*)(node + 0x4A);
            n++;
            node = RD(node);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { n = 0; }
    return n;
}
// Counts one new list-0 object under its type:subtype key (up to 16 kinds per second).
static void ShotTypeAdd(WORD t, WORD s)
{
    DWORD key = ((DWORD)t << 16) | s;
    for (DWORD i = 0; i < g_shTypesN; i++) if (g_shTypesS[i].key == key) { g_shTypesS[i].n++; return; }
    if (g_shTypesN < 16) { g_shTypesS[g_shTypesN].key = key; g_shTypesS[g_shTypesN].n = 1; g_shTypesN++; }
}
// Shot counter, once per collision pass: reads list 0, sorts the addresses, and merges with
// the previous pass: new addresses = shots fired, missing ones = shots ended (with lifetime).
// Also tracks battles (list 0 non-empty until empty for 5 s). Times itself.
static void ShotPass(DWORD obj, double nowMs)
{
    unsigned __int64 t0 = __rdtsc();
    DWORD n = ShotWalk(obj);
    if (n || g_shPrevN) {
        // sort addresses together with their type/subtype
        static DWORD idx[16384];
        for (DWORD i = 0; i < n; i++) idx[i] = i;
        std::sort(idx, idx + n, [](DWORD a, DWORD b) { return g_shCur[a] < g_shCur[b]; });
        static DWORD a2[16384]; static WORD t2[16384], s2[16384];
        for (DWORD i = 0; i < n; i++) { a2[i] = g_shCur[idx[i]]; t2[i] = g_shType[idx[i]]; s2[i] = g_shSub[idx[i]]; }
        DWORD i = 0, j = 0;
        while (i < n || j < g_shPrevN) {
            if (j >= g_shPrevN || (i < n && a2[i] < g_shPrev[j])) {          // new
                g_shCurBirth[i] = nowMs; g_shNewS++; g_shBNew++; ShotTypeAdd(t2[i], s2[i]); i++;
            } else if (i >= n || g_shPrev[j] < a2[i]) {                       // gone
                double life = nowMs - g_shBirth[j];
                g_shGoneS++; g_shBGone++; g_shLifeSumS += life; g_shLifeNS++; if (life > g_shLifeMaxS) g_shLifeMaxS = life;
                g_shBLifeSum += life; g_shBLifeN++; j++;
            } else { g_shCurBirth[i] = g_shBirth[j]; i++; j++; }              // still there
        }
        memcpy(g_shPrev, a2, n * sizeof(DWORD));
        memcpy(g_shBirth, g_shCurBirth, n * sizeof(double));
        g_shPrevN = n;
    }
    if (n > g_shMaxS) g_shMaxS = n;
    if (n > g_shBPeak) g_shBPeak = n;
    if (n) {
        if (!g_shInBattle) { g_shInBattle = true; g_shBattleNo++; g_shBattleStart = nowMs; }
        g_shLastNonEmpty = nowMs;
    }
    g_shPassesS++;
    g_shTicksS += __rdtsc() - t0;
}
static void ShotTick(ULONGLONG now)                // main thread, from FlushWindow
{
    if (!g_shotLog || now - g_shLastLog < 1000) return;
    double secs = (now - g_shLastLog) / 1000.0, t = (now - g_startTick) / 1000.0;
    g_shLastLog = now;
    if (g_shMaxS || g_shNewS || g_shGoneS) {
        double costMs = g_tscPerMs > 0 ? (double)g_shTicksS / g_tscPerMs / (g_shPassesS ? g_shPassesS : 1) : 0;
        char types[400]; size_t L = 0; types[0] = 0;
        for (DWORD k = 0; k < g_shTypesN; k++)
            L += _snprintf_s(types + L, sizeof(types) - L, _TRUNCATE, "%s%lu:%lu=%lu", k ? " " : "", g_shTypesS[k].key >> 16, g_shTypesS[k].key & 0xFFFF, g_shTypesS[k].n);
        fprintf(g_shotLog, "%.1f,%lu,%.1f,%.1f,%.0f,%.0f,%.4f,%s\n", t, g_shMaxS, g_shNewS / secs, g_shGoneS / secs,
                g_shLifeNS ? g_shLifeSumS / g_shLifeNS : 0.0, g_shLifeMaxS, costMs, types);
    }
    if (g_shInBattle && g_shPrevN == 0 && (double)(now - g_startTick) - g_shLastNonEmpty >= 5000.0) {
        double dur = (g_shLastNonEmpty - g_shBattleStart) / 1000.0;
        fprintf(g_shotLog, "# battle %lu: %.1f-%.1f s (%.0f s), shots fired %llu, ended %llu, peak in flight %lu, average lifetime %.0f ms%s\n",
                g_shBattleNo, g_shBattleStart / 1000.0, g_shLastNonEmpty / 1000.0, dur, g_shBNew, g_shBGone, g_shBPeak,
                g_shBLifeN ? g_shBLifeSum / g_shBLifeN : 0.0, g_shTruncated ? " (list cut at 16384!)" : "");
        g_shInBattle = false; g_shBNew = g_shBGone = 0; g_shBPeak = 0; g_shBLifeSum = 0; g_shBLifeN = 0;
    }
    fflush(g_shotLog);
    g_shNewS = g_shGoneS = g_shMaxS = g_shPassesS = 0; g_shLifeSumS = 0; g_shLifeNS = 0; g_shLifeMaxS = 0; g_shTicksS = 0; g_shTypesN = 0;
}

// Replaces the call at 0x43AF6F to the collision pass 0x45DC90 (__stdcall, obj = the pass's
// owner; lists at [obj+0x50]). Decides per pass: shadow (every 64th in ColMode 2), skip (copy
// taken, trusted-order skipping during the game's loop) or plain; runs the shot counter; then
// calls the game's pass and times it. The game's pass always runs: skipping happens inside it.
static void __stdcall Hook_Collide(DWORD obj)
{
    if (g_shotOn) {
        ShotPass(obj, (double)(GetTickCount64() - g_startTick));
    }
    if ((g_colCallNo % 30) == 0) {             // every 30th call: object counts
        DWORD n = CountColObjects(obj);
        g_colObjSamples++; g_colObjSum += n; if (n > g_colObjMax) g_colObjMax = n;
        g_colLastObjs = n;
    }
    bool shadow = false, skip = false;
    if (g_colMode == 1) shadow = g_colShadowEvery > 0 && (g_colCallNo % (DWORD)g_colShadowEvery) == 1;
    else if (g_colMode == 2) { shadow = (g_colCallNo % 64) == 1; skip = !shadow && g_colLastObjs >= (DWORD)g_colSkipMin; }
    g_colCallNo++;
    DWORD u0 = g_colModelUnsafeWin;
    if (shadow) {
        SnapTake(obj); ArrTake(obj); g_ocValid = false; g_ocPairNo = 0; g_colShadowOn = 1; g_curPredReject = 0;
        __try { g_colTab = RD(obj + 0x50); for (int c = 0; c < 32; c++) { g_copyHead[c] = RD(g_colTab + c * 0xC); g_copyTail[c] = RD(g_colTab + c * 0xC + 8); } }
        __except (EXCEPTION_EXECUTE_HANDLER) { g_colTab = 0; }
    }   // v1.16: + arrays for the order check
    if (skip) {
        g_snapCurGen++; ArrTake(obj); g_colSkipOn = 1;
        __try { g_skTab = RD(obj + 0x50); for (int c = 0; c < 32; c++) g_skTail[c] = RD(g_skTab + c * 0xC + 8); }
        __except (EXCEPTION_EXECUTE_HANDLER) { g_skTab = 0; }
        SkResetPass();
        DWORD t = 0; for (int c = 0; c < 32; c++) t += (DWORD)g_arr[c].size(); g_colLastObjs = t;
    }
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((CollideFn)ADDR_COLLIDE)(obj);
    QueryPerformanceCounter(&t1);
    g_colShadowOn = 0; g_curPredReject = 0; g_colSkipOn = 0;
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    if (shadow) { g_spCallsWin++; g_spMsSum += ms; g_totModelUnsafe += g_colModelUnsafeWin - u0; }
    else if (skip) { g_skCallsWin++; g_skMsSum += ms; }                                     // v1.15 (timing includes the copy)
    else { g_colCallsWin++; g_colMsSum += ms; if (ms > g_colMsMax) g_colMsMax = ms; }
}

struct DxImp { char name[48]; DWORD* slot; DWORD orig; volatile LONG calls; LONG last10; };
static DxImp g_dx[32];
static int   g_dxN;
static BYTE* g_dxStubs;
static int PrepareD3DXCounters(void)            // builds stubs; slots are written later (threads suspended)
{
    BYTE* exe = (BYTE*)GetModuleHandleA(NULL);
    BYTE* dx = (BYTE*)GetModuleHandleA("d3dx9_37.dll");
    if (!exe || !dx) return 0;
    PIMAGE_NT_HEADERS ntx = (PIMAGE_NT_HEADERS)(dx + ((PIMAGE_DOS_HEADER)dx)->e_lfanew);
    DWORD dxEnd = (DWORD)dx + ntx->OptionalHeader.SizeOfImage;
    PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)(exe + ((PIMAGE_DOS_HEADER)exe)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return 0;
    g_dxStubs = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_dxStubs) return 0;
    for (PIMAGE_IMPORT_DESCRIPTOR d = (PIMAGE_IMPORT_DESCRIPTOR)(exe + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char*)(exe + d->Name), "d3dx9_37.dll") != 0) continue;
        PIMAGE_THUNK_DATA32 names = (PIMAGE_THUNK_DATA32)(exe + d->OriginalFirstThunk);
        DWORD* iat = (DWORD*)(exe + d->FirstThunk);
        for (int i = 0; names[i].u1.AddressOfData && g_dxN < 32; i++) {
            DWORD cur = iat[i];
            if (cur < (DWORD)dx || cur >= dxEnd) continue;          // not pointing into d3dx9_37: leave it
            DxImp& m = g_dx[g_dxN];
            if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32) _snprintf_s(m.name, sizeof(m.name), _TRUNCATE, "#%lu", names[i].u1.Ordinal & 0xFFFF);
            else strncpy_s(m.name, sizeof(m.name), (const char*)((PIMAGE_IMPORT_BY_NAME)(exe + names[i].u1.AddressOfData))->Name, _TRUNCATE);
            m.slot = &iat[i]; m.orig = cur; m.calls = 0;
            BYTE* st = g_dxStubs + g_dxN * 16;                       // lock inc [calls]; jmp [orig]
            st[0] = 0xF0; st[1] = 0xFF; st[2] = 0x05; *(DWORD*)(st + 3) = (DWORD)&m.calls;
            st[7] = 0xFF; st[8] = 0x25; *(DWORD*)(st + 9) = (DWORD)&m.orig;
            g_dxN++;
        }
    }
    FlushInstructionCache(GetCurrentProcess(), g_dxStubs, 4096);
    return g_dxN;
}
// Points the game's d3dx9_37 import slots at the counting stubs (threads suspended).
static bool PatchD3DXSlots(void)
{
    for (int k = 0; k < g_dxN; k++) {
        DWORD old;
        if (!VirtualProtect(g_dx[k].slot, 4, PAGE_READWRITE, &old)) return false;
        InterlockedExchange((volatile LONG*)g_dx[k].slot, (LONG)(DWORD)(g_dxStubs + k * 16));
        VirtualProtect(g_dx[k].slot, 4, old, &old);
    }
    return true;
}
static void ColLogTick(ULONGLONG now)           // main thread, from FlushWindow
{
    if (!g_colLog || now - g_colLastLog < 10000) return;
    double secs = (now - g_colLastLog) / 1000.0;
    g_colLastLog = now;
    char line[1200]; size_t L = 0;
    L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, "%.1f,lists_max", (now - g_startTick) / 1000.0);
    for (int c = 0; c < 32; c++) { L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%lu", g_colClassMax[c]); g_colClassMax[c] = 0; }
    fprintf(g_colLog, "%s\n", line);
    if (g_dxN) {
        L = 0;
        L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, "%.1f,d3dx_calls_per_s", (now - g_startTick) / 1000.0);
        for (int k = 0; k < g_dxN; k++) {
            LONG c = InterlockedExchange(&g_dx[k].calls, 0);
            if (c) L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%s=%.0f", g_dx[k].name, c / secs);
        }
        fprintf(g_colLog, "%s\n", line);
    }
    fflush(g_colLog);
}

// v1.18: export tables of a few DLLs (to name profile addresses)
static void DumpExports(FILE* f, const char* modName)
{
    HMODULE h = GetModuleHandleA(modName);
    if (!h || !f) { if (f) fprintf(f, "# %s: not loaded\n", modName); return; }
    __try {
        BYTE* b = (BYTE*)h;
        PIMAGE_NT_HEADERS nt = (PIMAGE_NT_HEADERS)(b + ((PIMAGE_DOS_HEADER)b)->e_lfanew);
        IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        if (!dir.VirtualAddress) { fprintf(f, "# %s: no exports\n", modName); return; }
        PIMAGE_EXPORT_DIRECTORY ed = (PIMAGE_EXPORT_DIRECTORY)(b + dir.VirtualAddress);
        DWORD* funcs = (DWORD*)(b + ed->AddressOfFunctions);
        DWORD* names = (DWORD*)(b + ed->AddressOfNames);
        WORD* ords = (WORD*)(b + ed->AddressOfNameOrdinals);
        fprintf(f, "# %s base %08lX size %08lX: %lu functions, %lu names\n", modName, (DWORD)b, nt->OptionalHeader.SizeOfImage, ed->NumberOfFunctions, ed->NumberOfNames);
        for (DWORD i = 0; i < ed->NumberOfNames; i++) {
            DWORD rva = funcs[ords[i]];
            if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size) continue;   // forwarder
            fprintf(f, "%s,%08lX,%s\n", modName, (DWORD)b + rva, (const char*)(b + names[i]));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { fprintf(f, "# %s: read failed\n", modName); }
}
static void PathNextToDll(char* out, size_t n, const char* name);
// Writes the export tables of the system DLLs the profile shows (X3Perf-exports.log), so sampled
// addresses can be given names.
static void WriteExportMap(void)
{
    char path[MAX_PATH], name[64];
    strncpy_s(name, sizeof(name), "X3Perf-exports.log", _TRUNCATE);
    PathNextToDll(path, sizeof(path), name);
    FILE* f = _fsopen(path, "w", _SH_DENYWR);
    if (!f) return;
    const char* mods[] = { "ntdll.dll", "kernelbase.dll", "kernel32.dll", "d3dx9_37.dll", "d3d9.dll",
                           "msvcr80.dll", "msvcr90.dll", "msvcrt.dll", "ucrtbase.dll", "user32.dll", "win32u.dll" };
    for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); i++) DumpExports(f, mods[i]);
    fclose(f);
}

// v1.12: loaded modules (to name addresses in the profile)
static void LogModules(FILE* f)
{
    if (!f) return;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) { fprintf(f, "# modules: snapshot failed\n"); return; }
    MODULEENTRY32 me; me.dwSize = sizeof(me);
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
        fprintf(f, "# module %08lX-%08lX %s\n", (DWORD)me.modBaseAddr, (DWORD)me.modBaseAddr + me.modBaseSize, me.szModule);
    CloseHandle(snap);
    fflush(f);
}

// Wraps the game's Present wrapper 0x4DA500 (one caller, 0x4E3817): times Present, the interval
// between frames and which core class (P / E) the game thread is on. The game's call is unchanged.
static void __cdecl Hook_Present(void)
{
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((PresentFn)g_trampPresent)();
    QueryPerformanceCounter(&t1);
    if (GetCurrentThreadId() != g_mainTid) { g_presOther++; return; }
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    g_presWin++; g_totPresents++;
    g_presMsSum += ms; if (ms > g_presMsMax) g_presMsMax = ms;
    if (g_lastPresentQpc) {
        double f = (double)(t0.QuadPart - g_lastPresentQpc) * 1000.0 / (double)g_qpf.QuadPart;
        g_frameIntervals++; g_frameMsSum += f; if (f > g_frameMsMax) g_frameMsMax = f;
    }
    g_lastPresentQpc = t0.QuadPart;
    if (g_hybrid) {
        DWORD cpu = GetCurrentProcessorNumber();
        if (cpu < 64 && g_cpuClass[cpu] < g_cpuClassMax) { g_ecoreWin++; g_totEcore++; }
    }
}

// v1.11: efficiency class of each logical processor (12th-gen and later: P-cores class 1, E-cores 0)
static void ReadCoreClasses(char* desc, size_t n)
{
    desc[0] = 0;
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &len);
    if (!len) { strncpy_s(desc, n, "unavailable", _TRUNCATE); return; }
    std::vector<BYTE> buf(len);
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buf[0], &len)) {
        strncpy_s(desc, n, "unavailable", _TRUNCATE); return;
    }
    BYTE minC = 255, maxC = 0; int cores = 0;
    for (DWORD off = 0; off < len; ) {
        PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX e = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buf[off];
        if (!e->Size) break;
        if (e->Relationship == RelationProcessorCore) {
            BYTE cls = ((BYTE*)&e->Processor)[1];             // PROCESSOR_RELATIONSHIP.EfficiencyClass (byte 1)
            cores++; if (cls < minC) minC = cls; if (cls > maxC) maxC = cls;
            for (WORD g = 0; g < e->Processor.GroupCount; g++) {
                if (e->Processor.GroupMask[g].Group != 0) continue;
                KAFFINITY m = e->Processor.GroupMask[g].Mask;
                for (int b = 0; b < 32; b++) if (m & ((KAFFINITY)1 << b)) g_cpuClass[b] = cls;
            }
        }
        off += e->Size;
    }
    g_cpuClassMax = maxC; g_hybrid = cores > 0 && minC != maxC;
    char list[200]; size_t L = 0; list[0] = 0;
    for (int b = 0; b < 32 && L + 4 < sizeof(list); b++)
        if (GetActiveProcessorCount(0) > (DWORD)b) L += _snprintf_s(list + L, sizeof(list) - L, _TRUNCATE, "%d", g_cpuClass[b]);
    _snprintf_s(desc, n, _TRUNCATE, "%d cores, %lu logical; efficiency class per logical CPU 0..: %s; %s",
                cores, GetActiveProcessorCount(0), list, g_hybrid ? "HYBRID (lower class = E-core)" : "not hybrid");
}

static void FrameTimingBase(void)                 // v1.11: start a timing window (main thread)
{
    QueryPerformanceCounter(&g_winQpc);
    CpuNow(&g_winCycles, &g_winThread100ns, &g_winProc100ns);
    g_cpuBase = true;
    g_presWin = g_presOther = g_ecoreWin = 0; g_frameIntervals = 0;
    g_presMsSum = g_presMsMax = g_frameMsSum = g_frameMsMax = 0;
}

// Once per second on the game thread: writes the X3Perf.log row (frame, walk, cache, collision,
// controller, safety counters), the 10 s collide-log line and the shot-counter line, then
// resets the per-second counters.
static void FlushWindow(ULONGLONG now)
{
    if (g_frames == 0) { g_windowStart = now; FrameTimingBase(); return; }
    double ftWin = -1, ftCyc = -1, ftThr = -1, ftProc = -1;
    if (g_frameTiming && g_cpuBase) {
        LARGE_INTEGER q; QueryPerformanceCounter(&q);
        ULONG64 cyc; ULONGLONG thr, prc; CpuNow(&cyc, &thr, &prc);
        ftWin  = (double)(q.QuadPart - g_winQpc.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
        ftCyc  = g_tscPerMs > 0 && cyc ? (double)(cyc - g_winCycles) / g_tscPerMs : -1;
        ftThr  = thr ? (double)(thr - g_winThread100ns) / 10000.0 : -1;
        ftProc = prc ? (double)(prc - g_winProc100ns) / 10000.0 : -1;
    }
    double secs = (now - g_startTick) / 1000.0;
    double selfMs = g_tscPerMs > 0 ? (double)g_selfTicksSum / g_tscPerMs / g_frames : 0;
    ULONG chgTotal = 0; ULONGLONG relTot = 0, irrTot = 0;                               // v1.6/v1.7
    for (int i = 0; i < NUM_CHG; i++) { chgTotal += g_chgCalls[i]; relTot += g_chgRelevant[i]; irrTot += g_chgIrrelevant[i]; }
    Log(g_log, "%.1f,%s,%lu,%.3f,%.3f,%.0f,%.0f,%lu,%lu,%lu,%lu,%.3f,%.3f,%s,%d,%.0f,%I64u,%I64u,%ld,%I64u,"
               "%d,%lu,%lu,%lu,%lu,%lu,%lu,%.0f,%.0f,%lu,%I64u,%I64u,%lu,%lu,%lu,%.3f,%lu,%lu,%.3f,%.3f,%lu,%lu,%lu,%lu,%d,"
               "%d,%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%ld,%d,%lu,%lu,%lu,%.3f,%lu,%d,%lu,%lu,%d,%lu,%lu,%lu,%lu,%lu,%lu,"
               "%d,%lu,%.3f,%.3f,%.3f,%.3f,%.1f,%.1f,%.1f,%.1f,%lu,%d,%lu,%d,%lu,%lu,%lu,%lu,"
               "%d,%lu,%.3f,%.3f,%.0f,%.0f,%lu,"
               "%lu,%.3f,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,"
               "%d,%lu,%.3f,%lu,%lu,%lu,%lu,%lu,"
               "%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,"
               "%lu,%lu,%lu,%lu,%lu\n",
        secs, MODE_NAMES[g_frameMode], g_frames, g_msSum / g_frames, g_msMax,
        (double)g_visitsSum / g_frames, (double)g_activeSum / g_frames,
        g_cmpFrames, g_cmpMismatchFrames, g_cmpSkipped, g_fallbacks,
        selfMs, g_frameMode == MODE_REPLACEMENT ? g_msSum / g_frames - selfMs : 0.0,
        MP_NAMES[g_mathActive], (int)g_mathCompareActive,
        g_slerpFrames ? (double)g_slerpSum / g_slerpFrames : 0.0,
        g_mcCalls, g_mcDiffValues, g_mcMaxDiff, g_mcOver1,
        (int)(g_census && g_chgOk), g_cenFrames, g_cenHits, g_cenRebuilds, g_cenResumes, g_cenUncovered, g_cenSkipped,
        g_cenFrames ? (double)g_cenCacheSum / g_cenFrames : 0.0, g_cenFrames ? (double)g_cenActualSum / g_cenFrames : 0.0,
        chgTotal - g_chgWindowBase, relTot - g_relWindowBase, irrTot - g_irrWindowBase,
        g_cenStackChecks, g_cenStackMismatches, g_projFrames,
        (g_projFrames && g_tscPerMs > 0) ? (double)g_projTicks / g_tscPerMs / g_projFrames : 0.0,
        g_cenParentMismatches,
        g_cfFrames, g_cfFrames ? g_cfMsSum / g_cfFrames : 0.0, g_fullFrames ? g_fullMsSum / g_fullFrames : 0.0,
        g_cfRootFallbacks, g_cfResumes, g_safetyChecks, g_safetyFails, (int)g_cacheBroken,
        g_keyOk ? g_keyFast * (1 + 2 * g_keyHint + 4 * g_keyPrefetch) : -1, g_keyCompare,   // v1.9.1: 0 Original, 1+2 hint+4 prefetch
        g_ksCalls, g_ksNoSlot, g_ksHitSame, g_ksHitNext, g_ksMiss, g_ksCmp, g_ksCmpBad,
        LiveNodeCount(),
        g_msOk ? g_msFast : -1, g_msSteps, g_msSkipped,
        g_tfCalls, (g_tfCalls && g_tscPerMs > 0)
            ? (double)(((ULONGLONG)g_tfSumHi << 32) | g_tfSumLo) / g_tscPerMs / g_tfCalls : 0.0,
        g_pfDist,
        g_looseOk ? g_looseSkip : -1, g_looseVisits, g_sceneVisits,                        // v1.9.8 / v1.9.9
        g_newOk ? g_partialCreate : -1, g_newWin, g_newActiveWin, g_createOnlyWin, g_shadowOkWin, g_shadowBadWin, g_shadowFbWin,
        g_presOk && g_frameTiming ? 1 : 0, g_presWin,
        g_frameIntervals ? g_frameMsSum / g_frameIntervals : 0.0, g_frameMsMax,
        g_presWin ? g_presMsSum / g_presWin : 0.0, g_presMsMax,
        ftWin, ftCyc, ftThr, ftProc, g_ecoreWin, (int)g_hybrid, g_presOther,
        g_pendMode, g_pendCountLast, g_pendPrunedWin, g_pendUnsafeWin, g_pendExtraWin,
        g_colOk ? 1 : 0, g_colCallsWin, g_colCallsWin ? g_colMsSum / g_colCallsWin : 0.0, g_colMsMax,   // v1.13 (v1.14: per normal call)
        g_spCallsWin ? (double)g_spPairsWin / g_spCallsWin : 0.0,                                 // v1.14: pairs per shadow call
        g_colObjSamples ? (double)g_colObjSum / g_colObjSamples : 0.0, g_colObjMax,
        g_spCallsWin, g_spCallsWin ? g_spMsSum / g_spCallsWin : 0.0, g_spPairsWin,
        g_spGeoWin, g_spFlagWin, g_spNoPredWin, g_spUnknownWin, g_spStaleDiffWin, g_spStaleUnsafeWin,
        g_colModelUnsafeWin, g_colGenPassWin, g_spUnsafe1Win,
        g_colMode, g_skCallsWin, g_skCallsWin ? g_skMsSum / g_skCallsWin : 0.0,
        g_skSkippedWin, g_skHandedWin, g_skEndWin, g_skResyncWin, g_skLiveWin,
        g_ocLoopsWin, g_ocMatchWin, g_ocStartMissWin, g_ocNewTailWin, g_ocNewMidWin, g_ocAheadWin, g_ocBehindWin, g_ocOtherWin,
        g_skTrustWin, g_skFallbackWin, g_skFallPrevWin, g_skFallTailWin, g_skHashWin);                                           // v1.17, v1.17.1
    g_skTrustWin = g_skFallbackWin = g_skFallPrevWin = g_skFallTailWin = g_skHashWin = 0;
    g_ocLoopsWin = g_ocMatchWin = g_ocStartMissWin = g_ocNewTailWin = g_ocNewMidWin = g_ocAheadWin = g_ocBehindWin = g_ocOtherWin = 0;
    g_skCallsWin = g_skSkippedWin = g_skHandedWin = g_skEndWin = g_skResyncWin = g_skLiveWin = 0; g_skMsSum = 0;
    g_spCallsWin = g_spPairsWin = g_spGeoWin = g_spFlagWin = g_spNoPredWin = g_spUnknownWin = 0;
    g_spStaleDiffWin = g_spStaleUnsafeWin = g_colModelUnsafeWin = g_colGenPassWin = 0; g_spMsSum = 0; g_spUnsafe1Win = 0;
    g_pendPrunedWin = g_pendUnsafeWin = g_pendExtraWin = 0;
    g_colCallsWin = g_colPairsWin = g_colObjSamples = g_colObjSum = g_colObjMax = 0;
    g_colMsSum = g_colMsMax = 0;
    ColLogTick(now);
    ShotTick(now);
    FrameTimingBase();
    g_newWin = g_newActiveWin = g_createOnlyWin = g_shadowOkWin = g_shadowBadWin = g_shadowFbWin = 0;
    g_totLooseVisits += g_looseVisits; g_looseVisits = 0;
    g_totSceneVisits += g_sceneVisits; g_sceneVisits = 0;
    g_tfCalls = 0; g_tfSumLo = g_tfSumHi = 0;
    g_totMsSteps += g_msSteps; g_totMsSkipped += g_msSkipped; g_msSteps = g_msSkipped = 0;
    g_totKsCalls += g_ksCalls; g_totKsHit += g_ksHitSame + g_ksHitNext; g_totKsMiss += g_ksMiss;
    g_totKsCmp += g_ksCmp; g_totKsCmpBad += g_ksCmpBad;
    g_ksCalls = g_ksNoSlot = g_ksHitSame = g_ksHitNext = g_ksMiss = g_ksCmp = g_ksCmpBad = 0;
    g_cenParentMismatches = 0;
    g_cfFrames = g_cfRootFallbacks = g_cfResumes = g_safetyChecks = g_safetyFails = 0;
    g_cfMsSum = g_fullMsSum = 0; g_fullFrames = 0;
    g_chgWindowBase = chgTotal; g_relWindowBase = relTot; g_irrWindowBase = irrTot;
    g_frames = 0; g_msSum = 0; g_msMax = 0; g_visitsSum = g_activeSum = 0;
    g_selfTicksSum = 0;
    g_cmpFrames = g_cmpMismatchFrames = g_cmpSkipped = g_fallbacks = 0;
    g_slerpSum = 0; g_slerpFrames = 0;
    g_mcCalls = g_mcDiffValues = g_mcOver1 = 0; g_mcMaxDiff = 0;
    g_cenFrames = g_cenHits = g_cenRebuilds = g_cenResumes = g_cenUncovered = g_cenSkipped = 0;
    g_cenCacheSum = g_cenActualSum = 0; g_projFrames = 0; g_projTicks = 0;
    g_cenStackChecks = g_cenStackMismatches = 0;
    g_windowStart = now;
}

// v1.2: Ctrl+Shift+F9 cycles the allowed modes; switches only between frames
// v1.3: Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT directly (A/B timing)
static bool g_hotkey2Down;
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
    _snprintf_s(t, sizeof(t), _TRUNCATE, "%s [X3Perf: Walk %s | Math %s%s | Keys %s%s]", g_baseTitle,
                MODE_NAMES[g_mode], math, g_mathCompareActive ? " (compare)" : "",
                !g_keyOk ? "off" : !g_keyFast ? "Original" : g_keyHint ? (g_keyPrefetch ? "Fast hint+prefetch" : "Fast hint") : (g_keyPrefetch ? "Fast prefetch" : "Fast slots"), g_keyOk && g_keyCompare ? " (compare)" : "");
    SetWindowTextA(g_gameWnd, t);
}

static void SwitchMode(ULONGLONG now, int next)   // v1.3: walk mode, shared by both walk hotkeys
{
    FlushWindow(now);                             // close the window under the old mode
    g_mode = next;
    Log(g_log, "# %.1f s: mode switched to %s\n", (now - g_startTick) / 1000.0, MODE_NAMES[g_mode]);
    UpdateTitle();
    char say[64]; _snprintf_s(say, sizeof(say), _TRUNCATE, "Walk: %s", WALK_SPOKEN[g_mode]);
    Announce(say, g_mode);
}
static void SwitchMath(ULONGLONG now, int next)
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

// ---- v1.18.1: controller check (XInputGetState) ----------------------------------------------
// 1.18's profile: the game calls XInputGetState (XINPUT1_3 ordinal 2, through the thunk at 0x4FB456
// = jmp [0x532304]) from three places; with no controller connected each call makes XInput scan the
// registry and devices (RegOpenKeyEx, DeviceIoControl, SetupAPI), ~0.15-0.2 ms per frame in calm,
// and the same scan is what the game spun on while it was in the background. The IAT slot is
// pointed at Hook_XInputGetState, which always counts and times the real call (X3Perf-input.log).
//   XInputMode 0 OFF    : every call goes to XInput (measured only)
//   XInputMode 1 SHADOW : every call goes to XInput; counts the calls the cache WOULD have answered
//                         and how often XInput said "connected" when the cache would have said
//                         "not connected" (= how late a newly plugged-in controller would be seen)
//   XInputMode 2 ON     : after XInput reports ERROR_DEVICE_NOT_CONNECTED for a slot, that slot
//                         answers ERROR_DEVICE_NOT_CONNECTED by itself (state untouched) until
//                         XInputRetryMs has passed, then asks XInput again. A connected controller
//                         is never cached: every call for it goes to XInput.
// Also counted: failed calls that wrote to the caller's state buffer (the cache never writes; the
// game zeroes the buffer before two of the three calls and ignores it on failure in the third).
static const DWORD IAT_XINPUT_GETSTATE = 0x00532304;
static const DWORD ADDR_XINPUT_THUNK   = 0x004FB456;
static const BYTE  SIG_XINPUT_THUNK[]  = { 0xFF, 0x25, 0x04, 0x23, 0x53, 0x00 };
static const DWORD XIN_CALLS[3]        = { 0x004CE458, 0x004D420B, 0x004D5DE4 };   // call 0x4FB456
static const char* XIN_NAMES[3]        = { "OFF", "SHADOW", "ON" };
typedef DWORD (WINAPI *XInputGetState_t)(DWORD, void*);
static XInputGetState_t g_xinReal;
static bool      g_xinOk;
static int       g_xinMode = 2, g_xinRetryMs = 1000;
static FILE*     g_xinLog;
static ULONGLONG g_xinLastAsk[4];      // tick of the last real call that said "not connected"
static bool      g_xinAbsent[4];       // last real answer for the slot was "not connected"
static DWORD     g_xc[16];             // per-second counters (indices below)
enum { XC_CALLS, XC_REAL, XC_CACHED, XC_OK, XC_NC, XC_OTHER, XC_WOULD, XC_LATE, XC_WROTE,
       XC_S0, XC_S1, XC_S2, XC_SX, XC_BADIDX, XC_N };
static unsigned __int64 g_xcTicks, g_xcMax;
static unsigned __int64 g_xt[XC_N], g_xtTicks;   // session totals
static ULONGLONG g_xcLast;

static void XinFlush(ULONGLONG now)
{
    if (g_xinLog) {
        double ms = g_tscPerMs > 0 ? (double)g_xcTicks / g_tscPerMs : 0;
        double mx = g_tscPerMs > 0 ? (double)g_xcMax * 1000.0 / g_tscPerMs : 0;
        fprintf(g_xinLog, "%.1f,%s,%lu,%lu,%lu,%lu,%lu,%lu,%.3f,%.1f,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",
                (now - g_startTick) / 1000.0, XIN_NAMES[g_xinMode], g_xc[XC_CALLS], g_xc[XC_REAL], g_xc[XC_CACHED],
                g_xc[XC_OK], g_xc[XC_NC], g_xc[XC_OTHER], ms, mx, g_xc[XC_WOULD], g_xc[XC_LATE], g_xc[XC_WROTE],
                g_xc[XC_S0], g_xc[XC_S1], g_xc[XC_S2], g_xc[XC_SX], g_xc[XC_BADIDX]);
        fflush(g_xinLog);
    }
    for (int i = 0; i < XC_N; i++) { g_xt[i] += g_xc[i]; g_xc[i] = 0; }
    g_xtTicks += g_xcTicks; g_xcTicks = 0; g_xcMax = 0;
    g_xcLast = now;
}

static DWORD WINAPI Hook_XInputGetState(DWORD idx, void* state)
{
    DWORD site = (DWORD)_ReturnAddress();
    ULONGLONG now = GetTickCount64();
    g_xc[XC_CALLS]++;
    g_xc[site == XIN_CALLS[0] + 5 ? XC_S0 : site == XIN_CALLS[1] + 5 ? XC_S1 : site == XIN_CALLS[2] + 5 ? XC_S2 : XC_SX]++;
    bool cacheWouldAnswer = false;
    if (idx < 4) cacheWouldAnswer = g_xinAbsent[idx] && now - g_xinLastAsk[idx] < (ULONGLONG)g_xinRetryMs;
    else g_xc[XC_BADIDX]++;
    DWORD r;
    if (cacheWouldAnswer && g_xinMode == 2) {
        g_xc[XC_CACHED]++; g_xc[XC_NC]++;
        r = ERROR_DEVICE_NOT_CONNECTED;
    } else {
        BYTE before[16]; bool have = false;
        if (state) __try { memcpy(before, state, 16); have = true; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        unsigned __int64 t0 = __rdtsc();
        r = g_xinReal(idx, state);
        unsigned __int64 dt = __rdtsc() - t0;
        g_xc[XC_REAL]++; g_xcTicks += dt; if (dt > g_xcMax) g_xcMax = dt;
        if (r == ERROR_SUCCESS) g_xc[XC_OK]++; else if (r == ERROR_DEVICE_NOT_CONNECTED) g_xc[XC_NC]++; else g_xc[XC_OTHER]++;
        if (r != ERROR_SUCCESS && have) __try { if (memcmp(before, state, 16)) g_xc[XC_WROTE]++; } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (cacheWouldAnswer) {
            g_xc[XC_WOULD]++;                                        // SHADOW / OFF: the cache would have answered this one
            if (r != ERROR_DEVICE_NOT_CONNECTED) g_xc[XC_LATE]++;    // ... and would have been wrong
        } else if (idx < 4) {
            // a call the cache would also have made: it sets the cache's state
            g_xinAbsent[idx] = r == ERROR_DEVICE_NOT_CONNECTED;
            g_xinLastAsk[idx] = now;
        }
    }
    if (now - g_xcLast >= 1000) XinFlush(now);
    return r;
}

static bool XinCheck(void)
{
    if (!BytesMatch(ADDR_XINPUT_THUNK, SIG_XINPUT_THUNK, sizeof(SIG_XINPUT_THUNK))) {
        Log(g_log, "# controller check: bytes at 0x4FB456 differ - not hooked\n"); return false;
    }
    for (int k = 0; k < 3; k++) {
        BYTE sig[5]; sig[0] = 0xE8; *(DWORD*)(sig + 1) = ADDR_XINPUT_THUNK - (XIN_CALLS[k] + 5);
        if (!BytesMatch(XIN_CALLS[k], sig, 5)) { Log(g_log, "# controller check: call at %08lX differs - not hooked\n", XIN_CALLS[k]); return false; }
    }
    HMODULE xi = GetModuleHandleA("XINPUT1_3.dll"), owner = NULL;
    DWORD cur = *(DWORD*)IAT_XINPUT_GETSTATE;
    FARPROC want = xi ? GetProcAddress(xi, (LPCSTR)2) : NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)cur, &owner);
    if (!xi || owner != xi || (DWORD)want != cur) {
        Log(g_log, "# controller check: import slot 0x532304 = %08lX (XINPUT1_3 %p, ordinal 2 %p) - not hooked\n", cur, xi, want);
        return false;
    }
    g_xinReal = (XInputGetState_t)cur;
    return true;
}
static bool XinPatch(void)
{
    DWORD old;
    if (!VirtualProtect((void*)IAT_XINPUT_GETSTATE, 4, PAGE_READWRITE, &old)) return false;
    InterlockedExchange((volatile LONG*)IAT_XINPUT_GETSTATE, (LONG)(DWORD)&Hook_XInputGetState);
    VirtualProtect((void*)IAT_XINPUT_GETSTATE, 4, old, &old);
    return true;
}

static void PollHotkey(ULONGLONG now)
{
    bool mods = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    bool down = mods && (GetAsyncKeyState(VK_F9) & 0x8000);
    if (down && !g_hotkeyDown) {
        int next = (g_mode + 1) % 4;                                // v1.7.5: + CACHED
        if (next == MODE_REPLACEMENT && !g_allowReplacement) next = MODE_ORIGINAL;
        if (next == MODE_CACHED && !(g_allowCache && g_allowReplacement)) next = MODE_ORIGINAL;
        SwitchMode(now, next);
    }
    g_hotkeyDown = down;
    static bool down7prev;                                       // v1.7.5: REPLACEMENT <-> CACHED
    bool down7 = mods && (GetAsyncKeyState(VK_F7) & 0x8000);
    if (down7 && !down7prev && g_allowCache && g_allowReplacement)
        SwitchMode(now, g_mode == MODE_CACHED ? MODE_REPLACEMENT : MODE_CACHED);
    down7prev = down7;
    bool down2 = mods && (GetAsyncKeyState(VK_F10) & 0x8000);
    if (down2 && !g_hotkey2Down && g_allowReplacement)
        SwitchMode(now, g_mode == MODE_REPLACEMENT ? MODE_ORIGINAL : MODE_REPLACEMENT);
    g_hotkey2Down = down2;
    if (g_xinOk) {                                               // v1.18.1: controller check
        static bool downInsPrev;
        bool downIns = mods && (GetAsyncKeyState(VK_INSERT) & 0x8000);
        if (downIns && !downInsPrev) {
            FlushWindow(now);
            XinFlush(now);
            g_xinMode = g_xinMode == 1 ? 2 : g_xinMode == 2 ? 0 : 1;
            Log(g_log, "# %.1f s: controller check %s\n", (now - g_startTick) / 1000.0, XIN_NAMES[g_xinMode]);
            if (g_xinLog) { fprintf(g_xinLog, "# %.1f s: controller check %s\n", (now - g_startTick) / 1000.0, XIN_NAMES[g_xinMode]); fflush(g_xinLog); }
            Announce(g_xinMode == 2 ? "Controller: on" : g_xinMode == 1 ? "Controller: shadow" : "Controller: off", 11);
        }
        downInsPrev = downIns;
    }
    if (g_keyOk) {                                               // v1.9: key search
        static bool down6prev, down5prev;
        bool down6 = mods && (GetAsyncKeyState(VK_F6) & 0x8000);
        if (down6 && !down6prev) {
            FlushWindow(now);
            g_keyFast = !g_keyFast;
            Log(g_log, "# %.1f s: key search %s\n", (now - g_startTick) / 1000.0, g_keyFast ? "FAST" : "ORIGINAL");
            UpdateTitle();
            Announce(g_keyFast ? "Keys: Fast" : "Keys: Original", 11);
        }
        down6prev = down6;
        bool down5 = mods && (GetAsyncKeyState(VK_F5) & 0x8000);
        if (down5 && !down5prev) {
            FlushWindow(now);
            g_keyCompare = !g_keyCompare;
            Log(g_log, "# %.1f s: key compare %s\n", (now - g_startTick) / 1000.0, g_keyCompare ? "ON" : "OFF");
            UpdateTitle();
            Announce(g_keyCompare ? "Key compare on" : "Key compare off", 11);
        }
        down5prev = down5;
        static bool down4prev;                                   // v1.9.2: hint on/off inside Fast
        bool downF4 = mods && (GetAsyncKeyState(VK_F4) & 0x8000);
        if (downF4 && !down4prev) {
            FlushWindow(now);
            g_partialCreate = g_partialCreate == 1 ? 2 : g_partialCreate == 2 ? 0 : 1;   // v1.10 (was: key hint)
            Log(g_log, "# %.1f s: partial create %s\n", (now - g_startTick) / 1000.0,
                g_partialCreate == 2 ? "ON" : g_partialCreate == 1 ? "SHADOW" : "OFF");
            Announce(g_partialCreate == 2 ? "Create: on" : g_partialCreate == 1 ? "Create: shadow" : "Create: off", 11);
        }
        down4prev = downF4;
        static bool down1prev;                                   // v1.12: pending check mode
        bool downF1 = mods && (GetAsyncKeyState(VK_F1) & 0x8000);
        if (downF1 && !down1prev) {
            FlushWindow(now);
            g_pendMode = g_pendMode == 1 ? 2 : g_pendMode == 2 ? 0 : 1;
            Log(g_log, "# %.1f s: pending check %s\n", (now - g_startTick) / 1000.0,
                g_pendMode == 1 ? "NEW" : g_pendMode == 2 ? "CHECK" : "OLD");
            Announce(g_pendMode == 1 ? "Pending: new" : g_pendMode == 2 ? "Pending: check" : "Pending: old", 11);
        }
        down1prev = downF1;
        static bool down12prev;                                  // v1.15: collision mode
        bool downF12 = mods && (GetAsyncKeyState(VK_F12) & 0x8000);
        if (downF12 && !down12prev && g_colOk) {
            FlushWindow(now);
            g_colMode = g_colMode == 2 ? 1 : g_colMode == 1 ? 0 : 2;
            Log(g_log, "# %.1f s: collision %s\n", (now - g_startTick) / 1000.0,
                g_colMode == 2 ? "ON (skip)" : g_colMode == 1 ? "SHADOW" : "OFF");
            Announce(g_colMode == 2 ? "Collision: on" : g_colMode == 1 ? "Collision: shadow" : "Collision: off", 11);
        }
        down12prev = downF12;
        static ULONGLONG lastAB;                                 // v1.15.2: automatic on <-> off
        if (g_colABSecs > 0 && g_colOk) {
            if (!lastAB) lastAB = now;
            if (now - lastAB >= (ULONGLONG)g_colABSecs * 1000) {
                lastAB = now;
                FlushWindow(now);
                g_colMode = g_colMode == 2 ? 0 : 2;
                Log(g_log, "# %.1f s: collision %s (automatic A/B)\n", (now - g_startTick) / 1000.0, g_colMode == 2 ? "ON (skip)" : "OFF");
            }
        }
    }
    if (g_looseOk) {                                             // v1.9.8: loose list Skip <-> Walk (F2 was distance in 1.9.7)
        static bool down2prev;
        bool downF2 = mods && (GetAsyncKeyState(VK_F2) & 0x8000);
        if (downF2 && !down2prev) {
            FlushWindow(now);
            g_looseSkip = g_looseSkip == 2 ? 1 : g_looseSkip == 1 ? 0 : 2;              // v1.9.9: all -> loose -> off
            if (!g_scenesOk && g_looseSkip == 2) g_looseSkip = 1;
            Log(g_log, "# %.1f s: skip %s\n", (now - g_startTick) / 1000.0,
                g_looseSkip == 2 ? "ALL" : g_looseSkip == 1 ? "LOOSE ONLY" : "OFF");
            Announce(g_looseSkip == 2 ? "Skip: all" : g_looseSkip == 1 ? "Skip: loose" : "Skip: off", 11);
        }
        down2prev = downF2;
    }
    if (g_msOk) {                                                // v1.9.4: ms event loop
        static bool down3prev;
        bool downF3 = mods && (GetAsyncKeyState(VK_F3) & 0x8000);
        if (downF3 && !down3prev) {
            FlushWindow(now);
            g_msFast = !g_msFast;
            Log(g_log, "# %.1f s: ms loop %s\n", (now - g_startTick) / 1000.0, g_msFast ? "FAST" : "ORIGINAL");
            UpdateTitle();
            Announce(g_msFast ? "Loop: Fast" : "Loop: Original", 11);
        }
        down3prev = downF3;
    }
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
        char say[256], math[64];
        MathSpoken(math, sizeof(math));
        _snprintf_s(say, sizeof(say), _TRUNCATE, "X 3 Perf 1 point 18 point 3 ready. Walk: %s. %s.%s%s%s%s%s%s%s%s%s%s", WALK_SPOKEN[g_mode],
                    g_mathOk ? math : "Math: off", g_mathOk && g_mathCompareActive ? " Compare on." : "",
                    (g_census && g_chgOk) ? " Cache compare on." : " Cache compare off.",
                    !g_keyOk ? " Keys: off." : g_keyFast ? (g_keyCompare ? " Keys: Fast, compare on." : g_keyHint ? " Keys: Fast. Hint on." : " Keys: Fast. Hint off.")
                                                         : (g_keyCompare ? " Keys: Original, compare on." : " Keys: Original."),
                    !g_msOk ? " Loop: off." : g_msFast ? " Loop: Fast." : " Loop: Original.",
                    !g_looseOk ? " Skip: unavailable." : g_looseSkip == 2 ? " Skip: all." : g_looseSkip == 1 ? " Skip: loose." : " Skip: off.",
                    !g_newOk ? " Create: unavailable." : g_partialCreate == 2 ? " Create: on." : g_partialCreate == 1 ? " Create: shadow." : " Create: off.",
                    g_presOk && g_frameTiming ? " Frame timing on." : " Frame timing off.",
                    g_pendMode == 1 ? " Pending: new." : g_pendMode == 2 ? " Pending: check." : " Pending: old.",
                    !g_colOk ? " Collision: unavailable." : g_colMode == 2 ? " Collision: on." : g_colMode == 1 ? " Collision: shadow." : " Collision: off.",   // v1.13-v1.15
                    !g_xinOk ? " Controller: unavailable." : g_xinMode == 2 ? " Controller: on." : g_xinMode == 1 ? " Controller: shadow." : " Controller: off.");
        Announce(say, g_mode);
    }
    PollHotkey(now);
    if (!g_mainTid) {                                                            // v1.7.2 / v1.8; v1.11: id always (frame timing)
        g_mainTid = GetCurrentThreadId();
        if (g_writerTrace || g_profile)
            g_mainThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, g_mainTid);
        FrameTimingBase();                                                       // v1.11: first window starts here
    }
    if (g_writerTrace) FlushHits(now);
    if (g_mode != g_frameMode) { FlushWindow(now); g_frameMode = g_mode; }
    g_frameNo++;
    g_slerpSum += g_slerpCalls; g_slerpFrames++; g_slerpCalls = 0;   // v1.5: rotation calls per frame

    // v1.7: census set-up. dirtyMask = hooks that said "dirty" since the last walk started.
    bool shadowFrame = false;
    {
        LONG c = g_newN; bool over = g_newOverflow != 0;
        if (c > NEW_MAX) { c = NEW_MAX; over = true; }
        if (c > 0 || over) {
            g_newWin += (DWORD)c; g_totNew += (ULONGLONG)c;
            if (g_partialCreate > 0 && g_newOk) {
                if (over || AnyNewActive(c)) { g_chgDirty[4] = 1; g_newActiveWin++; g_totNewActive++; }
                else { g_createOnlyWin++; g_totCreateOnly++; if (g_partialCreate == 1) shadowFrame = true; }
            }
        }
        g_newN = 0; g_newOverflow = 0;
    }
    DWORD dirtyMask  = g_chgOk ? TakeMask(g_chgDirty) : 0;
    if (shadowFrame) dirtyMask |= SHADOW_BIT;                                      // v1.10: full frame, checked in CensusCheck
    DWORD calledMask = g_chgOk ? TakeMask(g_chgCalled) : 0;
    if (g_forceDirty) { dirtyMask |= 0x80000000u; g_forceDirty = 0; }               // v1.7.5: cached frame fell back
    bool cachedMode = g_frameMode == MODE_CACHED && !g_cacheBroken;
    bool safety = cachedMode && g_safetyEvery > 0 && (g_safetyPending || (g_frameNo % g_safetyEvery) == 0);
    g_frameCached = cachedMode && g_chgOk && g_cacheValid && g_relValid && !dirtyMask && !safety;
    g_cfFallback = false; g_cRootIdx = 0;
    g_censusOn = g_census && g_chgOk && !g_frameCached &&
                 (g_frameMode == MODE_REPLACEMENT || g_frameMode == MODE_CACHED);   // recording (full frames)
    g_diagOn = g_censusOn && g_frameMode == MODE_REPLACEMENT;
    g_actual.clear(); g_frameRoots.clear(); g_frameFallback = false;
    g_walkDirtyNew = 0; g_resumeIdx = -1;
    g_stackSampleAt = (g_diagOn && g_stackEvery > 0 && (g_frameNo % g_stackEvery) == 0) ? 1000 : 0;
    if (g_censusOn) RelStartBuild();
    g_pendModeFrame = g_pendMode;
    g_pseenOn = false;
    if (g_censusOn && g_pendModeFrame != 1) { g_treeBuild->curGen++; g_treeBuild->count = 0; g_treeBuild->valid = true; }
    if (g_censusOn && g_pendModeFrame != 0) PseenBuild(g_pendList);
    g_pendCountLast = (DWORD)g_pendList.size();
    bool proj = false;
    if (g_diagOn && g_cacheValid && !dirtyMask && g_projectEvery > 0 && (g_frameNo % g_projectEvery) == 0) {
        ProjectPass();                            // before the walk, so memory is as cold as the walk sees it
        proj = true;                              // this frame's walk is not timed (the pass warmed the cache)
    }
    ULONG before[NUM_CHG];
    for (int i = 0; i < NUM_CHG; i++) before[i] = g_chgCalls[i];

    g_visits = 0; g_active = 0; g_selfTicks = 0;   // v1.3.1: reset per-node timing
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    ((DriverFn)g_trampDriver)();                  // the driver; top-level visits go through Hook_Visit
    QueryPerformanceCounter(&t1);

    for (int i = 0; i < NUM_CHG; i++) g_chgDuringWalk[i] += g_chgCalls[i] - before[i];
    if (g_frameCached) {
        g_cfFrames++; g_totCf++;
        if (g_cfFallback || g_cRootIdx != g_croots.size()) g_forceDirty = 1;      // rebuild next frame
    } else if (g_censusOn) {
        CensusCheck(dirtyMask, calledMask, safety);
        g_safetyPending = safety && (dirtyMask != 0 || !g_cacheValid);            // retry until a clean frame
        if (g_pendModeFrame != 1) { if (!g_frameFallback) TreeSwap(); else g_treeValid = false; }   // v1.7.3 (v1.12: modes 0/2)
        else g_treeValid = false;
    } else InvalidateCache();                     // not recording: start fresh when census resumes
    g_censusOn = false;

    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    if (!proj) {                                  // v1.6: projection frames are not timed
        g_frames++;
        g_msSum += ms; if (ms > g_msMax) g_msMax = ms;
        g_visitsSum += g_visits; g_activeSum += g_active;
        g_selfTicksSum += g_selfTicks;
        if (g_frameMode == MODE_COMPARE) g_cmpFrames++;
        if (g_frameCached) g_cfMsSum += ms; else { g_fullMsSum += ms; g_fullFrames++; }
    }
    if (now - g_windowStart >= 1000) FlushWindow(now);
    if (now - g_lastHookDump >= 60000) { g_lastHookDump = now; DumpHooks((now - g_startTick) / 1000.0); }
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

// v1.6: 0x48A890 starts "test byte [eax+18h],1 / je 0x48A8CB" (short jump): the
// trampoline re-creates the test and the jump with a 32-bit offset, then continues.
static DWORD MakeTramp48A890(void)
{
    BYTE* t = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return 0;
    memcpy(t, (void*)0x0048A890, 4);                              // test byte ptr [eax+18h],1
    t[4] = 0x0F; t[5] = 0x84;                                     // je 0x48A8CB (rel32)
    *(DWORD*)(t + 6) = 0x0048A8CB - ((DWORD)t + 10);
    t[10] = 0xE9;                                                 // jmp 0x48A896
    *(DWORD*)(t + 11) = 0x0048A896 - ((DWORD)t + 15);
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
                if (g_keyOk)
                    for (int k = 0; k < 3 && ok; k++)
                        if (InRange(c.Eip, KEY_SITES[k], 5)) ok = false;
                if (g_msOk && InRange(c.Eip, ADDR_MSINC, STEAL_MSINC)) ok = false;
                if (g_tfOk && (InRange(c.Eip, ADDR_TF0, 5) || InRange(c.Eip, ADDR_TF1, 5))) ok = false;
                if (g_looseOk && InRange(c.Eip, ADDR_LOOSE, 15)) ok = false;
                if (g_scenesOk && InRange(c.Eip, ADDR_SCENES, 6)) ok = false;
                if (g_newOk) for (int k = 0; k < 3 && ok; k++) if (InRange(c.Eip, NEW_SITES[k], 5)) ok = false;
                if (g_presOk && InRange(c.Eip, ADDR_PRESENT, 5)) ok = false;
                if (g_colOk && (InRange(c.Eip, SITE_COLLIDE_CALL, 5) || InRange(c.Eip, ADDR_PAIRSTART, 7) || InRange(c.Eip, ADDR_GENPASS, 7))) ok = false;   // v1.13 / v1.14
                if (g_chgOk)
                    for (int k = 0; k < NUM_CHG && ok; k++)
                        if (InRange(c.Eip, CHG[k].addr, CHG[k].steal)) ok = false;
                if (!ok) break;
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

static int ParseMode(const char* s)
{
    if (!_stricmp(s, "CACHED")) return MODE_CACHED;
    if (!_stricmp(s, "COMPARE")) return MODE_COMPARE;
    if (!_stricmp(s, "REPLACEMENT")) return MODE_REPLACEMENT;
    return MODE_ORIGINAL;
}

static int ParseMathPath(const char* s)
{
    for (int i = 0; i < 5; i++) if (!_stricmp(s, MP_NAMES[i])) return i;
    return MP_AUTO;
}

static DWORD WINAPI InstallThread(LPVOID)
{
    char ini[MAX_PATH], name[MAX_PATH], path[MAX_PATH], modeStr[32], mathStr[32];
    PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
    GetPrivateProfileStringA("X3Perf", "Mode", "ORIGINAL", modeStr, sizeof(modeStr), ini);
    g_allowReplacement = GetPrivateProfileIntA("X3Perf", "AllowReplacement", 0, ini);
    g_maxMismatchDetails = GetPrivateProfileIntA("X3Perf", "MaxMismatchDetails", 50, ini);
    GetPrivateProfileStringA("X3Perf", "MathPath", "Auto", mathStr, sizeof(mathStr), ini);
    g_mathCompare = GetPrivateProfileIntA("X3Perf", "MathCompare", 1, ini);
    g_voice       = GetPrivateProfileIntA("X3Perf", "Voice", 1, ini);
    g_census          = GetPrivateProfileIntA("X3Perf", "Census", 1, ini);
    g_projectEvery    = GetPrivateProfileIntA("X3Perf", "ProjectEvery", 10, ini);
    g_maxCacheDetails = GetPrivateProfileIntA("X3Perf", "MaxCacheDetails", 200, ini);
    g_stackEvery      = GetPrivateProfileIntA("X3Perf", "StackCheckEvery", 50, ini);
    g_writerTrace     = GetPrivateProfileIntA("X3Perf", "WriterTrace", 1, ini);
    g_allowCache      = GetPrivateProfileIntA("X3Perf", "AllowCache", 0, ini);
    g_safetyEvery     = GetPrivateProfileIntA("X3Perf", "SafetyEvery", 120, ini);
    g_profile         = GetPrivateProfileIntA("X3Perf", "Profile", 0, ini);                    // v1.8 (v1.9.3: default 0; v1.11.1: 1)
    g_profEvery       = GetPrivateProfileIntA("X3Perf", "ProfileEvery", 30, ini);
    if (g_profEvery < 5) g_profEvery = 5;
    g_profTop         = GetPrivateProfileIntA("X3Perf", "ProfileTop", 5000, ini);
    if (g_profTop < 100) g_profTop = 100;
    g_keyFast         = GetPrivateProfileIntA("X3Perf", "KeyFast", 1, ini);
    g_keyHint         = GetPrivateProfileIntA("X3Perf", "KeyHint", 1, ini);
    g_keyPrefetch     = GetPrivateProfileIntA("X3Perf", "KeyPrefetch", 1, ini);
    g_msFast          = GetPrivateProfileIntA("X3Perf", "MsLoopFast", 1, ini);
    g_pfDist          = GetPrivateProfileIntA("X3Perf", "PrefetchDistance", 6, ini);
    g_looseSkip       = GetPrivateProfileIntA("X3Perf", "SkipMode", 2, ini);                   // v1.9.8 LooseSkip; v1.9.9 SkipMode 0-2
    g_partialCreate   = GetPrivateProfileIntA("X3Perf", "PartialCreate", 2, ini);              // v1.10 (v1.11: default 2 on)
    if (g_partialCreate < 0 || g_partialCreate > 2) g_partialCreate = 2;
    g_frameTiming     = GetPrivateProfileIntA("X3Perf", "FrameTiming", 1, ini);
    g_pendMode        = GetPrivateProfileIntA("X3Perf", "PendMode", 1, ini);
    g_collideMeasure  = GetPrivateProfileIntA("X3Perf", "CollideMeasure", 1, ini);
    g_d3dxCount       = GetPrivateProfileIntA("X3Perf", "D3DXCount", 0, ini);                  // v1.13 (v1.14: default 0)
    g_colShadowEvery  = GetPrivateProfileIntA("X3Perf", "ColShadowEvery", 8, ini);
    g_colMode         = GetPrivateProfileIntA("X3Perf", "ColMode", 2, ini);
    g_xinMode         = GetPrivateProfileIntA("X3Perf", "XInputMode", 2, ini);                 // v1.18.1 (v1.18.2: default 2)
    g_xinRetryMs      = GetPrivateProfileIntA("X3Perf", "XInputRetryMs", 1000, ini);
    if (g_xinMode < 0 || g_xinMode > 2) g_xinMode = 1;
    if (g_xinRetryMs < 1) g_xinRetryMs = 1;
    if (g_colMode < 0 || g_colMode > 2) g_colMode = 2;
    g_colABSecs       = GetPrivateProfileIntA("X3Perf", "ColABSeconds", 0, ini);
    g_colSkipMin      = GetPrivateProfileIntA("X3Perf", "ColSkipMinObjects", 0, ini);          // v1.15.3 (v1.17: default 0)
    if (g_pendMode < 0 || g_pendMode > 2) g_pendMode = 1;
    if (g_looseSkip < 0 || g_looseSkip > 2) g_looseSkip = 2;
    if (g_pfDist < 1 || g_pfDist > 64) g_pfDist = 6;
    g_keyCompare      = GetPrivateProfileIntA("X3Perf", "KeyCompare", 0, ini);
    g_mode = ParseMode(modeStr);
    if (g_mode == MODE_REPLACEMENT && !g_allowReplacement) g_mode = MODE_ORIGINAL;
    if (g_mode == MODE_CACHED && !(g_allowCache && g_allowReplacement)) g_mode = MODE_ORIGINAL;
    g_frameMode = g_mode;

    GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_log = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CompareFile", "X3Perf-compare.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_cmpLog = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CacheFile", "X3Perf-cache.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_cacheLog = _fsopen(path, "a", _SH_DENYWR);
    GetPrivateProfileStringA("X3Perf", "CollideFile", "X3Perf-collide.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_colLog = _fsopen(path, "a", _SH_DENYWR);
    g_shotOn = GetPrivateProfileIntA("X3Perf", "ShotCount", 1, ini) != 0;
    if (g_shotOn) {
        GetPrivateProfileStringA("X3Perf", "ShotFile", "X3Perf-shots.log", name, sizeof(name), ini);
        PathNextToDll(path, sizeof(path), name);
        g_shotLog = _fsopen(path, "a", _SH_DENYWR);
    }
    GetPrivateProfileStringA("X3Perf", "InputFile", "X3Perf-input.log", name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_xinLog = _fsopen(path, "a", _SH_DENYWR);

    SYSTEMTIME st; GetLocalTime(&st);
    Log(g_log, "# X3Perf 1.18.3 session %04d-%02d-%02d %02d:%02d:%02d, Mode=%s, AllowReplacement=%d, MathPath=%s, MathCompare=%d, Voice=%d, Census=%d, ProjectEvery=%d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, MODE_NAMES[g_mode], g_allowReplacement,
        mathStr, g_mathCompare, g_voice, g_census, g_projectEvery);
    Log(g_cmpLog, "# X3Perf 1.18.3 compare session %04d-%02d-%02d %02d:%02d:%02d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    Log(g_cacheLog, "# X3Perf 1.18.3 cache session %04d-%02d-%02d %02d:%02d:%02d\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    Log(g_colLog, "# X3Perf 1.18.3 collide session %04d-%02d-%02d %02d:%02d:%02d; lines: seconds,lists_max,<objects in each of the 32 lists, max per 10 s> and seconds,d3dx_calls_per_s,name=calls/s\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    Log(g_shotLog, "# X3Perf 1.18.3 shots session %04d-%02d-%02d %02d:%02d:%02d (collision list 0, read once per pass)\n"
                   "seconds,in_flight_max,new_per_s,ended_per_s,avg_lifetime_ms,max_lifetime_ms,own_ms_per_pass,new_by_type:subtype\n",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    Log(g_xinLog, "# X3Perf 1.18.3 input session %04d-%02d-%02d %02d:%02d:%02d\n"
                  "seconds,mode,calls,real_calls,cached,connected,not_connected,other_result,real_ms,real_us_max,"
                  "would_cache,would_be_wrong,failed_call_wrote_state,site_4CE458,site_4D420B,site_4D5DE4,site_other,bad_index\n",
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

    // v1.9: keyframe search call sites (all three or none)
    g_keyOk = BytesMatch(ADDR_KEYSEARCH, SIG_KEYSEARCH, sizeof(SIG_KEYSEARCH));
    for (int k = 0; k < 3 && g_keyOk; k++) g_keyOk = KeySiteMatches(KEY_SITES[k]);
    Log(g_log, "# key search: %s; start %s; Fast = hint %s + prefetch %s; compare %s\n",
        g_keyOk ? "call sites redirected" : "bytes differ - not hooked", g_keyFast ? "FAST" : "ORIGINAL",
        g_keyHint ? "on" : "off", g_keyPrefetch ? "on" : "off", g_keyCompare ? "on" : "off");

    g_msOk = BytesMatch(ADDR_MSINC, SIG_MSINC, sizeof(SIG_MSINC));
    g_tfOk = BytesMatch(ADDR_TF0, SIG_TF0, 5) && BytesMatch(ADDR_TF1, SIG_TF1, 5);
    g_looseOk = BytesMatch(ADDR_LOOSE, SIG_LOOSE, sizeof(SIG_LOOSE));
    g_scenesOk = g_looseOk && BytesMatch(ADDR_SCENES, SIG_SCENES, sizeof(SIG_SCENES));
    g_newOk = true;
    for (int k = 0; k < 3; k++) if (!BytesMatch(NEW_SITES[k], NEW_SIGS[k], 5)) g_newOk = false;
    Log(g_log, "# new-node recorder: %s; PartialCreate %d (%s)\n", g_newOk ? "on" : "bytes differ - off (creations stay full frames)",
        g_partialCreate, g_partialCreate == 2 ? "ON" : g_partialCreate == 1 ? "SHADOW" : "OFF");
    g_presOk = g_frameTiming && BytesMatch(ADDR_PRESENT, SIG_PRESENT, sizeof(SIG_PRESENT));
    {
        BYTE callSig[5]; callSig[0] = 0xE8; *(DWORD*)(callSig + 1) = ADDR_COLLIDE - (SITE_COLLIDE_CALL + 5);
        g_colOk = g_collideMeasure && BytesMatch(SITE_COLLIDE_CALL, callSig, 5)
               && BytesMatch(ADDR_COLLIDE, SIG_COLLIDE, sizeof(SIG_COLLIDE))
               && BytesMatch(ADDR_PAIRSTART, SIG_PAIRSTART, sizeof(SIG_PAIRSTART))      // v1.14 (1.13's 0x45E9D0 counter removed)
               && BytesMatch(ADDR_GENPASS, SIG_GENPASS, sizeof(SIG_GENPASS));
        int nd = g_d3dxCount ? PrepareD3DXCounters() : 0;
        Log(g_log, "# collision pass 0x45DC90: %s; D3DX import counters: %d\n",
            !g_collideMeasure ? "off (ini)" : g_colOk ? "timed; shadow pair filter on every ColShadowEvery-th call" : "bytes differ - off", nd);
    }
    {
        char cores[300]; ReadCoreClasses(cores, sizeof(cores));
        Log(g_log, "# frame timing: %s; CPU: %s\n", !g_frameTiming ? "off (ini)" : g_presOk ? "Present wrapper 0x4DA500 timed" : "bytes at 0x4DA500 differ - off", cores);
        LogModules(g_log);
        WriteExportMap();
    }
    g_xinOk = XinCheck();
    Log(g_log, "# controller check (XInputGetState via 0x532304): %s; start %s, retry %d ms\n",
        g_xinOk ? "hooked" : "off", XIN_NAMES[g_xinMode], g_xinRetryMs);
    Log(g_log, "# scene-list loops: %s\n", g_scenesOk ? "replaced" : "bytes differ - not hooked");
    Log(g_log, "# loose-list loop: %s; start %s\n", g_looseOk ? "replaced" : "bytes differ - not hooked",
        g_looseSkip ? "SKIP" : "WALK");
    Log(g_log, "# transform pass timing: %s\n", g_tfOk ? "on" : "bytes differ - off");
    Log(g_log, "# ms event loop: %s; start %s\n", g_msOk ? "increment hooked" : "bytes differ - not hooked",
        g_msFast ? "FAST" : "ORIGINAL");

    // v1.6: change hooks, all-or-nothing (a partial set would report false "unexplained" changes)
    g_chgOk = g_census != 0;
    for (int i = 0; i < NUM_CHG && g_chgOk; i++)
        if (!BytesMatch(CHG[i].addr, CHG[i].sig, sizeof(CHG[i].sig))) {
            Log(g_log, "# census disabled: bytes at %08lX (%s) differ - no change hooks installed\n", CHG[i].addr, CHG[i].name);
            g_chgOk = false;
        }
    for (int i = 0; i < NUM_CHG && g_chgOk; i++) {
        g_chgTramp[i] = CHG[i].addr == 0x0048A890 ? MakeTramp48A890() : MakeTrampoline(CHG[i].addr, CHG[i].steal);
        if (!g_chgTramp[i]) { Log(g_log, "# census disabled: no trampoline memory\n"); g_chgOk = false; }
    }
    if (g_chgOk) { g_actual.reserve(65536); g_cache.reserve(65536); }

    // v1.7.2: writer trace (vectored handler + helper thread); nothing is armed until needed
    if (g_writerTrace && g_chgOk) {
        g_veh = AddVectoredExceptionHandler(1, WriterVeh);
        g_dbgEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
        HANDLE th = (g_veh && g_dbgEvent) ? CreateThread(NULL, 0, DbgThread, NULL, 0, NULL) : NULL;
        if (th) CloseHandle(th); else { g_writerTrace = 0; Log(g_log, "# writer trace unavailable\n"); }
    } else g_writerTrace = 0;

    // v1.8: sampling profiler
    if (g_profile) {
        GetPrivateProfileStringA("X3Perf", "ProfileFile", "X3Perf-profile.log", name, sizeof(name), ini);
        PathNextToDll(path, sizeof(path), name);
        g_profLog = _fsopen(path, "a", _SH_DENYWR);
        if (g_profLog) {
            fprintf(g_profLog, "# X3Perf 1.18.3 profile session %04d-%02d-%02d %02d:%02d:%02d; columns: table,address,samples_all,samples_in_walk\n",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            HANDLE ph = CreateThread(NULL, 0, ProfThread, NULL, 0, NULL);
            if (ph) CloseHandle(ph); else g_profile = 0;
        } else g_profile = 0;
    }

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
    g_dry.reserve(65536); g_live.reserve(65536);
    g_trampDriver = MakeTrampoline(ADDR_DRIVER, STEAL_DRIVER);
    g_trampVisit  = MakeTrampoline(ADDR_VISIT, STEAL_VISIT);
    if (!g_trampDriver || !g_trampVisit) { Log(g_log, "# ABORT: could not allocate trampolines\n"); return 0; }
    DWORD slerpTramp = 0;
    if (g_mathOk) {
        slerpTramp = MakeTrampoline(ADDR_SLERP, STEAL_SLERP);
        if (!slerpTramp) { g_mathOk = false; g_mathActive = MP_X87; Log(g_log, "# math path disabled: no trampoline\n"); }
    }

    if (g_presOk) {
        g_trampPresent = MakeTrampoline(ADDR_PRESENT, 5);                      // mov eax,[0x604C34]: absolute, safe to copy
        if (!g_trampPresent) { g_presOk = false; Log(g_log, "# frame timing off: no trampoline\n"); }
    }

    bool suspended = false;
    for (int tries = 0; tries < 200 && !suspended; tries++) {
        suspended = SuspendOthersSafely();
        if (!suspended) Sleep(5);
    }
    if (!suspended) { Log(g_log, "# ABORT: could not find a safe moment to patch\n"); return 0; }

    g_startTick = g_windowStart = GetTickCount64();
    g_colLastLog = g_startTick;
    g_lastHookDump = g_startTick;
    bool ok = WriteJump(ADDR_DRIVER, STEAL_DRIVER, (DWORD)&Hook_Driver);
    if (ok) ok = WriteJump(ADDR_VISIT, STEAL_VISIT, (DWORD)&Hook_Visit);   // v1.2: always (needed by every mode)
    if (ok && g_mathOk) {
        g_trampSlerp = slerpTramp;
        ok = WriteJump(ADDR_SLERP, STEAL_SLERP, (DWORD)&Hook_Slerp);
    }
    for (int i = 0; ok && g_chgOk && i < NUM_CHG; i++)
        ok = WriteJump(CHG[i].addr, CHG[i].steal, (DWORD)CHG[i].stub);
    for (int k = 0; ok && g_keyOk && k < 3; k++)
        ok = WriteCall(KEY_SITES[k], (DWORD)KEY_STUBS[k]);
    if (ok && g_msOk) ok = WriteJump(ADDR_MSINC, STEAL_MSINC, (DWORD)&Hook_MsInc);
    if (ok && g_tfOk) ok = WriteJump(ADDR_TF1, 5, (DWORD)&Hook_Tf1);                 // v1.9.5 (end first)
    if (ok && g_tfOk) ok = WriteJump(ADDR_TF0, 5, (DWORD)&Hook_Tf0);
    if (ok && g_looseOk) {
        ok = WriteJump(ADDR_LOOSE + 2, 7, (DWORD)&Hook_Loose);                 // 0x48FE07: jmp ours + 2 nop
        if (ok) {
            static const BYTE shortJmp[2] = { 0xEB, 0x00 };                     // 0x48FE05: jmp short 0x48FE07
            DWORD old;
            ok = VirtualProtect((void*)ADDR_LOOSE, 2, PAGE_EXECUTE_READWRITE, &old) != 0;
            if (ok) { memcpy((void*)ADDR_LOOSE, shortJmp, 2); VirtualProtect((void*)ADDR_LOOSE, 2, old, &old);
                      FlushInstructionCache(GetCurrentProcess(), (void*)ADDR_LOOSE, 2); }
        }
    }
    if (ok && g_scenesOk) ok = WriteJump(ADDR_SCENES, 6, (DWORD)&Hook_Scenes);
    for (int k = 0; ok && g_newOk && k < 3; k++) ok = WriteJump(NEW_SITES[k], 5, (DWORD)NEW_STUBS[k]);
    if (ok && g_presOk) ok = WriteJump(ADDR_PRESENT, 5, (DWORD)&Hook_Present);
    if (ok && g_colOk) ok = WriteJump(ADDR_PAIRSTART, 7, (DWORD)&Hook_PairStart)
                         && WriteJump(ADDR_GENPASS, 7, (DWORD)&Hook_GenPass)
                         && WriteCall(SITE_COLLIDE_CALL, (DWORD)&Hook_Collide);
    if (ok && g_dxN) ok = PatchD3DXSlots();
    if (ok && g_xinOk) ok = XinPatch();
    ResumeAll();

    if (!ok) { Log(g_log, "# ERROR: patch write failed\n"); return 0; }
    Log(g_log, "# hooks installed. Walk: Ctrl+Shift+F9 cycles, Ctrl+Shift+F10 ORIGINAL<->REPLACEMENT. "
               "Math: Ctrl+Shift+F11 cycles path, Ctrl+Shift+F8 toggles compare. Census: %s (needs walk REPLACEMENT)\n",
        g_chgOk ? "on, 18 change hooks" : "off");
    Log(g_log, "seconds,mode,frames,walk_ms_avg,walk_ms_max,visits_avg,active_avg,compare_frames,compare_mismatched_roots,"
               "compare_skipped_roots,depth_fallbacks,pernode_work_ms_avg,traversal_ms_avg,"
               "math_path,math_compare,rotation_calls_per_frame,math_cmp_calls,math_cmp_diff_values,math_cmp_max_diff,math_cmp_diffs_over_1,"
               "census,census_frames,cache_usable_frames,rebuild_frames,resume_frames,uncovered_frames,census_skipped,"
               "cache_size_avg,active_list_avg,change_hook_calls,relevant_calls,not_relevant_calls,"
               "stack_checks,stack_mismatches,projection_frames,projection_pass_ms_avg,parent_mismatches,"
               "cached_frames,walk_ms_cached_avg,walk_ms_full_avg,cached_root_fallbacks,cached_resumes,safety_checks,safety_failures,cache_off,"
               "key_mode,key_compare,key_calls,key_no_hint_slot,key_hit_same,key_hit_next,key_miss,key_cmp_checks,key_cmp_mismatches,"
               "live_nodes,ms_loop,ms_steps,ms_skipped,tf_calls,tf_ms_avg,pf_dist,skip_mode,loose_visits,scene_visits,"
               "create_mode,new_nodes,new_active_frames,create_only_frames,shadow_ok,shadow_bad,shadow_fallback,"
               "frame_timing,presents,frame_ms_avg,frame_ms_max,present_ms_avg,present_ms_max,"
               "window_ms,main_cpu_ms,main_cpu_ms_coarse,process_cpu_ms,ecore_frames,hybrid,presents_other_thread,"
               "pend_mode,pending,pend_pruned,pend_unsafe,pend_extra_kept,"
               "collide_on,collide_calls,collide_ms_per_call,collide_ms_max_call,collide_pairs_per_call,collide_objects_avg,collide_objects_max,"
               "shadow_calls,shadow_ms_per_call,shadow_pairs,pred_reject_geometry,pred_reject_flags,pred_none,pred_unknown,"
               "snap_diff,snap_unsafe,model_unsafe,generic_accepts,snap_unsafe_refresh,"
               "col_mode,skip_calls,skip_ms_per_call,pairs_skipped,pairs_handed,list_ends,resyncs,live_reads,"
               "order_loops,order_match,order_loop_start_miss,order_new_at_tail,order_new_elsewhere,order_skipped_copy,order_backwards,order_other_list,"
               "trusted_skips,fallbacks,fallback_prev,fallback_tail,hash_lookups\n");   // v1.11, v1.12, v1.13   // v1.10   // v1.9 / v1.9.2 / v1.9.4 / v1.9.5 / v1.9.7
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
