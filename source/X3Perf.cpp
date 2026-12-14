#if !defined(_M_IX86)
#error X3Perf must be built as 32-bit x86 (use the "x86 Native Tools Command Prompt").
#endif
#define WIN32_LEAN_AND_MEAN
// ===========================================================================================
// X3Perf.dll - performance patches for X3: Terran Conflict 3.4 (Steam), loaded
// into the running game by X3PerfInject.exe. Nothing on disk is changed.
//
// HOW TO READ THIS FILE
//   Every feature follows the same pattern:
//     1. A signature check: the exact bytes at the game address must match
//     (BytesMatch), or the
//        feature is not installed. All addresses are for X3TC.exe 3.4 at base
//        0x00400000.
//     2. A redirect: a call target, a jump or an import slot is pointed at code
//     in this file.
//     3. A fast path with a switch back to the game's own code (hotkey and
//     X3Perf.ini), plus
//        Shadow / Compare / Check modes that run both and count disagreements.
//     4. A safety net at runtime (periodic checked walks, shadow passes, SEH
//     around every read of
//        game memory). Any failure returns the feature to the game's code for
//        the session.
//   All patched code runs on the game's main thread. Extra threads: install,
//   speech, beep, profiler sampler (Profile=1) and the writer-trace helper
//   (WriterTrace=1).
//
// SECTION MAP (in file order)
//   Target addresses, state ............. kAddrDriver / kSigVisit, g_* walk
//   state, Log Calling into the game ............... GameDword, IsActive,
//   VisitSelf, CallSelf, CallOriginal Relevant set and filters ............
//   RelLookup / RelInsert / FiltMaybe / RelAddActive Pending "seen" check
//   ................ PseenBuild / PseenVisit / PseenWasSeen Walker (REPLACEMENT
//   / COMPARE)
//   ...... Walk, WalkLoop, WalkResume, StackCheck Keyframe search hints
//   ............... KeySearchC, KeyStub0-2, PrefetchKeys Millisecond loop,
//   transform timing .. Hook_MsInc, Hook_Tf0 / Hook_Tf1 Cached walk
//   ......................... CachedRoot, TopLevelVisit, Hook_Visit Idle-root
//   skip ...................... LooseLoopC / Hook_Loose, SceneLoopC /
//   Hook_Scenes Rotation maths ...................... DetectCpu, ResolvePath,
//   MathDispatch, Hook_Slerp Speech ..............................
//   SpeechThread, Announce Change hooks (cache invalidation) ... kChgHooks
//   table, ChgStub*, ChgCheck, StartPost, SortPre/Post Pending set, new nodes
//   .............. PendAdd / PendPrune, NewNodeRecord, Hook_NewA/B/X Census and
//   cache checks ............. ProjectPass, SimulateCached, CensusCheck,
//   DumpHooks Writer trace (debug registers) ...... WriterVeh, DbgThread,
//   ArmWatch, WatchSwap Sampling profiler ................... ProfThread,
//   ProfAdd, ProfDump Frame timing ........................ Hook_Present,
//   CpuNow, FlushWindow Collision pass ...................... CountColObjects,
//   SnapTake, ArrTake, SkipFrom,
//                                         PredictPairI, OrderCheck,
//                                         ColPairShadow, Hook_PairStart,
//                                         Hook_GenPass, Hook_Collide
//   Shot counter ........................ ShotWalk, ShotPass, ShotTick
//   D3DX counters, export map ........... PrepareD3DXCounters, WriteExportMap
//   Controller check .................... Hook_XInputGetState, XinCheck,
//   XinPatch Hotkeys and per-frame driver ........ PollHotkey, Hook_Driver
//   Patching helpers .................... BytesMatch, MakeTrampoline,
//   WriteJump, SuspendOthersSafely Setup ...............................
//   InstallThread, DllMain
//
// MORE
//   ARCHITECTURE.md (components, addresses, safety checks), USAGE.md (settings,
//   hotkeys, logs), CHANGELOG.md (what changed in each version and what testing
//   showed; the long version history that used to open this file lives there
//   now, and in the sealed 1.18.3 folder). Development standards:
//   STYLE_GUIDE.md.
//
// Version 1.19.3 (stage 4 of the style pass). 1.19: comments. 1.19.1:
// clang-format (Google, 80 columns) and Google names for globals
// (g_snake_case), constants and enumerators (kName). 1.19.2: locals, parameters
// and struct members in snake_case. 1.19.3: macros replaced by typed constants
// (constexpr, same types as the old literals) and inline functions (GameDword
// for the old RD(), KeyTime for KT()). Kept as macros on purpose:
// WIN32_LEAN_AND_MEAN, KEY_STUB and CHG_STUB (they generate naked assembly
// stubs, which templates cannot). Inline assembly, the signature tables and the
// assembly macros are excluded from formatting (clang-format off). Runtime text
// says 1.19.3 (same length, so no data moves).
// ===========================================================================================

#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <share.h>
#include <string.h>
#include <xmmintrin.h>  // v1.2: _mm_prefetch
#include <vector>       // v1.2: COMPARE sequences
#include <intrin.h>     // v1.3.1: __rdtsc
#include <immintrin.h>  // v1.4: _xgetbv (instruction only; no SSE code is generated in this file)
#include "Slerp.h"
#include <sapi.h>  // v1.5: Windows speech
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "sapi.lib")    // v1.5: CLSID_SpVoice / IID_ISpVoice
#pragma comment(lib, "user32.lib")  // v1.2 build fix: GetAsyncKeyState (hotkey)
#pragma comment(lib, "winmm.lib")   // v1.8: timeBeginPeriod (1 ms sleep
                                    // resolution for the sampler)
#include <mmsystem.h>
#include <algorithm>
// v1.2: C4733 warns that VisitSelf writes FS:[0]. That is intended: it rebuilds
// the game's own SEH frame, and the handler (0x5304D0) lives in X3TC.exe, which
// is what Windows checks it against, not this DLL.
#pragma warning(disable : 4733)

// ---------------------------------------------------------------------------
// Target addresses and expected bytes (X3TC.exe 3.4, fixed base 0x400000)
// ---------------------------------------------------------------------------
static const DWORD kAddrDriver = 0x0048FDF0;
static const DWORD kAddrVisit = 0x0048FB50;
static const DWORD kAddrSelfwork = 0x0048FB84;
static const DWORD kAddrCollected = 0x00604708;

// clang-format off
static const BYTE kSigDriver[] = { 0xA1,0x4C,0x46,0x60,0x00, 0x53, 0x56, 0x8B,0x70,0x28,
                                   0x33,0xDB, 0x39,0x1E, 0x57, 0x89 };
// clang-format on
// v1.2: extended to cover the whole prologue, the child loop and the first
// instruction of the per-node work, because the self-only thunk depends on
// them.
// clang-format off
static const BYTE kSigVisit[]  = {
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
// clang-format on
static const int kStealDriver = 5;
static const int kStealVisit = 8;

// v1.2: modes
enum {
  kModeOriginal = 0,
  kModeCompare = 1,
  kModeReplacement = 2,
  kModeCached = 3
};  // v1.7.5: CACHED
static const char* kModeNames[] = {"ORIGINAL", "COMPARE", "REPLACEMENT",
                                   "CACHED"};

// ---------------------------------------------------------------------------
// State (game main thread only, except during installation)
// ---------------------------------------------------------------------------
static HMODULE g_self;
static FILE* g_log;
static FILE* g_cmp_log;
static int g_mode = kModeOriginal;  // v1.2: requested mode
static int g_frame_mode;            // v1.2: mode used for the current frame
static int g_allow_replacement;
static int g_max_mismatch_details = 50;

static DWORD g_tramp_driver;
static DWORD g_tramp_visit;
static bool g_has_sse;  // v1.4: set by DetectCpu() before any hook runs

static volatile LONG g_in_walk;    // v1.2: 1 while a top-level visit is running
static volatile LONG g_recording;  // v1.2: COMPARE: record nested visits
static volatile LONG g_visits;
static LONG g_active;
static unsigned __int64
    g_self_ticks;  // v1.3.1: TSC ticks spent in per-node work this frame
static double g_tsc_per_ms;                // v1.3.1: TSC calibration
static unsigned __int64 g_self_ticks_sum;  // v1.3.1: per-second accumulator
static HWND g_game_wnd;
static char g_base_title[256];

// v1.2: COMPARE state
static std::vector<DWORD> g_dry, g_live;
static LONG g_dry_visits, g_live_visits;
static bool g_dry_aborted;
static DWORD g_frame_no;

// per-second accumulators
static LARGE_INTEGER g_qpf;
static ULONGLONG g_start_tick, g_window_start;
static DWORD g_frames;
static double g_ms_sum, g_ms_max;
static ULONGLONG g_visits_sum, g_active_sum;
static DWORD g_cmp_frames, g_cmp_mismatch_frames, g_cmp_skipped, g_fallbacks,
    g_mismatch_details;
static bool g_hotkey_down;

// Writes one formatted line to a log file and flushes it at once (so a crash
// loses nothing). A NULL file (log not opened) is ignored.
static void Log(FILE* f, const char* fmt, ...) {
  if (!f) return;
  va_list ap;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fflush(f);
}

// ---------------------------------------------------------------------------
// v1.2: calling into the game
// ---------------------------------------------------------------------------
// Reads a 32-bit value from game memory. volatile: the game may change it at
// any time, so every read really happens (same as the former GameDword()
// macro). Callers that can meet a bad pointer hold an SEH frame (__try).
static __forceinline volatile DWORD& GameDword(DWORD a) {
  return *(volatile DWORD*)a;
}

// True if scene node n does animation work this frame: it has a cut (+0x258)
// and is not paused (flag 0x200 in +0x1F4), or it is forced active (flag
// 0x1000). Same test as the game's.
static inline bool IsActive(DWORD n) {
  DWORD flags = GameDword(n + 0x1F4);
  return (GameDword(n + 0x258) != 0 && !(flags & 0x200)) || (flags & 0x1000);
}

// Self-only entry: the original prologue of 0x48FB50, byte-for-byte in effect,
// then a jump past the child loop to 0x48FB84. The original epilogue returns to
// our caller. ECX = node.
// clang-format off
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
// clang-format on

// Runs the game's own per-node work for one node (no children): VisitSelf with
// ECX = node.
__declspec(noinline) static void CallSelf(DWORD node) {
  // clang-format off
    __asm {
        mov  ecx, node
        call VisitSelf
    }
  // clang-format on
}

// Runs the game's complete original visit (node and its whole subtree) via the
// trampoline. Used for subtrees deeper than our stack and in ORIGINAL / COMPARE
// modes.
__declspec(noinline) static void CallOriginal(DWORD node) {
  // clang-format off
    __asm {
        mov  ecx, node
        call dword ptr [g_tramp_visit]
    }
  // clang-format on
}

// ---------------------------------------------------------------------------
// v1.2: iterative walker, equivalent to the original recursion:
//   c = [n+0C]; while [c] != 0 { visit(c); c = [c] (read after visit) };
//   self(n)
// dry = true: no calls, record active nodes in pre-order (for COMPARE).
// ---------------------------------------------------------------------------
constexpr int kMaxDepth = 4096;
struct Frame {
  DWORD node;
  DWORD child;
};
static Frame g_stack[kMaxDepth];

// v1.6: census state (game main thread only)
static int g_census = 1;  // ini Census
static bool g_census_on;  // census runs this frame (REPLACEMENT only)
static bool
    g_frame_fallback;  // a depth fallback happened: frame not comparable
static std::vector<DWORD>
    g_actual;  // nodes that did work this frame, in visit order
static std::vector<DWORD> g_cache;  // simulated cached list
static bool g_cache_valid;
static FILE* g_cache_log;  // v1.7: declared here (used by StackCheck)
// v1.7.5: per-root cache and the cached walk
struct RootRec {
  DWORD root, b, e;
  bool rel;
  bool loose;
  BYTE list;
  DWORD scene;
};  // v1.9.8 loose; v1.9.9 list (1 loose, 2 scene+8, 3 scene+0x1C) and scene
static volatile LONG
    g_in_loose;  // v1.9.8: the driver's loose-list loop is running (our C loop)
static volatile LONG g_root_list;  // v1.9.9: list of the root being visited (0
                                   // unknown, 1 loose, 2 scene+8, 3 scene+0x1C)
static volatile DWORD g_root_scene;         // v1.9.9: its scene
static std::vector<RootRec> g_frame_roots;  // full frame: every root with work
                                            // or relevant at cache time
static std::vector<RootRec>
    g_croots;      // cache: roots with cached nodes, ranges into g_cache
struct KeyHint {   // v1.9 / v1.9.1: 64 bytes, one per cached node
  const int* rec;  // v1.9.1: ScenePose path record (0x58 bytes)
  const int* arr[3];
  int idx[3];           // key array and last index, channels 0-2
  const char* last[6];  // v1.9.1: last key of each of the 6 channels
  int pad[3];
};
static std::vector<KeyHint> g_hints;  // v1.9: parallel to g_cache
static bool g_diag_on;       // parent / stack diagnostics (CACHE-COMPARE only)
static bool g_frame_cached;  // this frame uses the cache
static bool g_cf_fallback;   // cached frame switched to full walking
static size_t g_c_root_idx;  // next expected cached root
static int g_allow_cache, g_safety_every = 120;
static bool g_cache_broken;  // safety check failed: cache off for the session
static DWORD g_cf_frames, g_cf_root_fallbacks, g_cf_resumes, g_cf_chain_fails,
    g_safety_checks, g_safety_fails;
static ULONGLONG g_tot_cf, g_tot_cf_fallbacks, g_tot_cf_resumes, g_tot_safety,
    g_tot_safety_fails;
static double g_cf_ms_sum, g_full_ms_sum;
static DWORD g_full_frames;
static volatile LONG g_force_dirty;
static bool g_safety_pending;  // safety frame was dirty: check on the next
                               // clean full frame
static DWORD g_cur_root;       // v1.7: root of the current top-level visit
static volatile LONG
    g_walk_dirty_new;  // v1.7: a hook said "dirty" while the walk ran
static long g_resume_idx =
    -1;  // v1.7: actual-list index where a cached walk would resume
static LONG
    g_stack_sample_at;  // v1.7: also check the stack at this active-node count
static DWORD g_cen_stack_checks,
    g_cen_stack_mismatches;  // v1.7 (per log window)
static ULONGLONG g_tot_stack_checks, g_tot_stack_mismatches;
static int g_stack_details;

// --- v1.7.1: "relevant" set = cached nodes (flag 1) and their ancestors (flag
// 2), built during every full walk from the walker's own stack (exact ancestors
// in walk order) into a second table, swapped in when the cache is rebuilt from
// that walk. ---
constexpr int kRelBits = 18;
constexpr unsigned kRelSize = 1u << kRelBits;
struct RelTable {
  DWORD key[kRelSize];
  DWORD gen[kRelSize];
  BYTE flag[kRelSize];
  DWORD cur_gen, count;
  bool valid;
};
static RelTable g_rel_a, g_rel_b;
static RelTable* g_rel = &g_rel_a;        // used by the hooks (matches g_cache)
static RelTable* g_rel_build = &g_rel_b;  // being built by this frame's walk
static bool g_rel_valid;
static DWORD g_rel_overflows;
static inline DWORD RelHash(DWORD k) {
  return ((k >> 3) * 2654435761u) >> (32 - kRelBits);
}
// Relevant-set lookup (open addressing, generation-tagged so clearing is O(1)).
// Returns the node's flags: 1 = cached node, 2 = ancestor of a cached node, 0 =
// not relevant.
static BYTE RelLookup(DWORD k) {
  RelTable* t = g_rel;
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return t->flag[h];
    h = (h + 1) & (kRelSize - 1);
  }
}
// Inserts key k with flags f into relevant table t (flags are OR-ed if
// present).
static bool RelInsert(RelTable* t, DWORD k, BYTE f)  // true if new
{
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) {
      t->gen[h] = t->cur_gen;
      t->key[h] = k;
      t->flag[h] = f;
      t->count++;
      return true;
    }
    if (t->key[h] == k) {
      t->flag[h] |= f;
      return false;
    }
    h = (h + 1) & (kRelSize - 1);
  }
}
// v1.8.1: bit filter over the relevant set (one bit per key, 2^20 bits = 128
// KB, fits the L2 cache). Bit clear = key certainly not in the set; bit set =
// maybe, do the real lookup. Double-buffered and swapped together with g_rel /
// g_rel_build.
constexpr int kFiltBits = 20;
constexpr unsigned kFiltWords = 1u << (kFiltBits - 5);
static DWORD g_filt_a[kFiltWords], g_filt_b[kFiltWords];
static DWORD* g_filt = g_filt_a;        // matches g_rel
static DWORD* g_filt_build = g_filt_b;  // matches g_rel_build
static ULONGLONG g_tot_filt_skip, g_tot_filt_pass, g_tot_filt_false,
    g_tot_root_direct;  // v1.8.1 counters
static inline DWORD FiltHash(DWORD k) {
  return ((k >> 3) * 0x85EBCA6Bu) >> (32 - kFiltBits);
}
static inline void FiltSet(DWORD* f, DWORD k) {
  DWORD h = FiltHash(k);
  f[h >> 5] |= 1u << (h & 31);
}
static inline bool FiltMaybe(DWORD k) {
  DWORD h = FiltHash(k);
  return ((g_filt[h >> 5] >> (h & 31)) & 1) != 0;
}
// Starts building the next relevant set and filter (double-buffered; swapped in
// by RebuildCache).
static void RelStartBuild(void) {
  g_rel_build->cur_gen++;
  g_rel_build->count = 0;
  g_rel_build->valid = true;
  memset(g_filt_build, 0, sizeof(g_filt_a));
}
// Called by the walker for an active node n whose frame is g_stack[sp-1]: n and
// every node below it on the stack (its ancestors) become relevant.
static void RelAddActive(DWORD n, int sp) {
  RelTable* t = g_rel_build;
  if (!t->valid) return;
  RelInsert(t, n, 1);
  FiltSet(g_filt_build, n);  // v1.8.1: filter too
  for (int j = sp - 2; j >= 0; j--) {
    if (!RelInsert(t, g_stack[j].node, 2))
      break;  // already there: so are its ancestors
    FiltSet(g_filt_build, g_stack[j].node);
  }
  if (t->count > kRelSize / 2) {
    t->valid = false;
    g_rel_overflows++;
  }
}
// v1.7.3: "tree" set = every node the last full walk visited (double-buffered
// like above)
static RelTable g_tree_a, g_tree_b;
static RelTable* g_tree = &g_tree_a;
static RelTable* g_tree_build = &g_tree_b;
static bool g_tree_valid;
// Tree set (1.7.3): was node k visited by the last full walk? Used by PendMode
// 0 / 2 only.
static BYTE TreeLookup(DWORD k) {
  RelTable* t = g_tree;
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// Adds a visited node to the tree set being built (gives up, marking it
// invalid, if over half full).
static inline void TreeAdd(DWORD n) {
  RelTable* t = g_tree_build;
  if (!t->valid) return;
  RelInsert(t, n, 1);
  if (t->count > kRelSize / 2) t->valid = false;
}
static void TreeSwap(void) {
  RelTable* t = g_tree;
  g_tree = g_tree_build;
  g_tree_build = t;
  g_tree_valid = g_tree->valid;
}
static void InvalidateCache(void) {
  g_cache_valid = false;
  g_rel_valid = false;
}
static void PendPrune(void);

// v1.12: pending-node "seen in this walk" check (replaces the per-node tree set
// in PendMode 1/2)
static int g_pend_mode = 1;  // 0 old tree set, 1 new, 2 check (old decides)
static int g_pend_mode_frame = 1;  // mode used by the current full walk
constexpr int kPseenFiltBits = 16;
static DWORD g_pseen_filt[1u << (kPseenFiltBits - 5)];
static std::vector<DWORD>
    g_pseen_key;  // open addressing, power of two, 0 = empty
static std::vector<BYTE> g_pseen_seen;
static DWORD g_pseen_mask;
static bool g_pseen_on;  // built for this walk
static DWORD g_pend_pruned_win, g_pend_unsafe_win, g_pend_extra_win,
    g_pend_count_last;
static ULONGLONG g_tot_pend_unsafe, g_tot_pend_extra, g_tot_pend_pruned;
static inline DWORD PseenHash(DWORD k) { return (k >> 3) * 2654435761u; }
static inline DWORD PseenFiltHash(DWORD k) {
  return ((k >> 3) * 0x85EBCA6Bu) >> (32 - kPseenFiltBits);
}
// Builds the per-walk "seen" table for the pending nodes (PendMode 1): a small
// hash table plus an 8 KB bit filter, so each node the walk visits costs one
// bit test (PseenVisit).
static void PseenBuild(const std::vector<DWORD>& list) {
  memset(g_pseen_filt, 0, sizeof(g_pseen_filt));
  DWORD cap = 64;
  while (cap < list.size() * 2 + 2) cap <<= 1;
  g_pseen_key.assign(cap, 0);
  g_pseen_seen.assign(cap, 0);
  g_pseen_mask = cap - 1;
  for (size_t i = 0; i < list.size(); i++) {
    DWORD k = list[i];
    if (!k) continue;
    DWORD h = PseenHash(k) & g_pseen_mask;
    while (g_pseen_key[h] && g_pseen_key[h] != k) h = (h + 1) & g_pseen_mask;
    g_pseen_key[h] = k;
    DWORD f = PseenFiltHash(k);
    g_pseen_filt[f >> 5] |= 1u << (f & 31);
  }
  g_pseen_on = true;
}
static inline void PseenVisit(DWORD n)  // every visited node: one bit test
{
  DWORD f = PseenFiltHash(n);
  if (!((g_pseen_filt[f >> 5] >> (f & 31)) & 1)) return;
  DWORD h = PseenHash(n) & g_pseen_mask;
  for (;;) {
    DWORD k = g_pseen_key[h];
    if (!k) return;
    if (k == n) {
      g_pseen_seen[h] = 1;
      return;
    }
    h = (h + 1) & g_pseen_mask;
  }
}
static bool PseenWasSeen(DWORD n)  // false = not seen or unknown (keep)
{
  if (!g_pseen_on || g_pseen_key.empty()) return false;
  DWORD h = PseenHash(n) & g_pseen_mask;
  for (;;) {
    DWORD k = g_pseen_key[h];
    if (!k) return false;
    if (k == n) return g_pseen_seen[h] != 0;
    h = (h + 1) & g_pseen_mask;
  }
}
// Makes the nodes that did work in this full walk the new cache: per-root
// ranges (g_croots), node list (g_cache), hint slots, and swaps in the relevant
// set / filter built by the same walk. Then prunes the pending set. Called only
// after a clean, fully checked full walk.
static void RebuildCache(void) {
  g_croots.clear();
  for (size_t i = 0; i < g_frame_roots.size(); i++)
    if (g_frame_roots[i].e > g_frame_roots[i].b)
      g_croots.push_back(g_frame_roots[i]);
  g_cache.swap(g_actual);
  g_cache_valid = true;
  if (g_hints.size() < g_cache.size())
    g_hints.resize(g_cache.size() +
                   1024);  // v1.9 (old slots: checked before use)
  RelTable* t = g_rel;
  g_rel = g_rel_build;
  g_rel_build = t;
  DWORD* f = g_filt;
  g_filt = g_filt_build;
  g_filt_build = f;
  g_rel_valid = g_rel->valid;
  PendPrune();
}

// v1.7.1: parent pointer check (R6) for every active node
static DWORD g_cen_parent_mismatches;
static ULONGLONG g_tot_parent_mismatches;
static int g_parent_details;

// v1.7: the walker has just finished node n's own work and popped it (sp =
// frames left). A cached walk resuming here would rebuild the stack from n's
// parent chain (+0x18) up to the current root, each level pointing at the next
// child to visit. Check that this equals the real walker's stack.
static DWORD g_chain[kMaxDepth];
static void StackCheck(DWORD n, int sp, const char* why) {
  g_cen_stack_checks++;
  g_tot_stack_checks++;
  int k = 0;
  DWORD x = n;
  bool ok = true;
  while (x != g_cur_root) {
    DWORD p = GameDword(x + 0x18);
    if (!p || k >= kMaxDepth) {
      ok = false;
      break;
    }
    g_chain[k++] = p;
    x = p;
  }
  bool chain_ok = ok;
  if (ok && k != sp) ok = false;
  for (int j = 0; ok && j < sp; j++) {
    DWORD en = g_chain[k - 1 - j];
    DWORD ec = (j == sp - 1) ? GameDword(n) : g_chain[k - 2 - j];
    if (g_stack[j].node != en || g_stack[j].child != ec) ok = false;
  }
  if (!ok) {
    g_cen_stack_mismatches++;
    g_tot_stack_mismatches++;
    if (g_stack_details < 50) {
      g_stack_details++;
      Log(g_cache_log,
          "STACK-MISMATCH (%s) frame %lu: node %08lX root %08lX real depth %d, "
          "parent chain %s, chain length %d\n",
          why, g_frame_no, n, g_cur_root, sp,
          chain_ok ? "reached the root" : "did NOT reach the root", k);
    }
  }
}

// Prefetches the three lines of a node the walker reads first: links, flags
// (+0x1F4), cut (+0x258).
static inline void Prefetch3(DWORD n) {
  if (!n) return;
  _mm_prefetch((const char*)n, _MM_HINT_T0);
  _mm_prefetch((const char*)(n + 0x1F4), _MM_HINT_T0);
  _mm_prefetch((const char*)(n + 0x258), _MM_HINT_T0);
}

static void WalkLoop(int sp, bool dry);
// Full walk of one root's subtree in the game's exact order (iterative version
// of 0x48FB50). dry = true (COMPARE): only records which nodes would do work,
// calls nothing in the game.
static void Walk(DWORD root, bool dry) {
  g_stack[0].node = root;
  g_stack[0].child = GameDword(root + 0x0C);
  if (dry) {
    g_dry_visits++;
    if (IsActive(root)) g_dry.push_back(root);
  } else {
    g_visits++;
    if (g_census_on) {
      if (g_pend_mode_frame != 1) TreeAdd(root);
      if (g_pseen_on) PseenVisit(root);
    }
  }  // v1.7.3; v1.12
  WalkLoop(1, dry);
}

// v1.7.5: the walker loop, also used to resume after a cached node (stack
// prepared by caller)
static void WalkLoop(int sp, bool dry) {
  while (sp > 0) {
    Frame* f = &g_stack[sp - 1];
    DWORD c = f->child;
    DWORD cnext = c ? GameDword(c) : 0;
    if (cnext != 0) {  // c is a real child (not the sentinel)
      if (sp >=
          kMaxDepth) {  // too deep: hand this subtree to the original code
        if (dry) {
          g_dry_aborted = true;
          return;
        }
        g_fallbacks++;
        g_frame_fallback = true;  // v1.6: subtree not recorded by the census
        CallOriginal(c);  // g_in_walk is set, so nested visits go straight to
                          // the original
        f->child = GameDword(c);
        continue;
      }
      if (g_has_sse)
        Prefetch3(
            cnext);  // v1.4: prefetch is an SSE instruction: only if supported
      g_stack[sp].node = c;
      g_stack[sp].child = GameDword(c + 0x0C);
      sp++;
      if (dry) {
        g_dry_visits++;
        if (IsActive(c)) g_dry.push_back(c);
      } else {
        g_visits++;
        if (g_census_on) {
          if (g_pend_mode_frame != 1) TreeAdd(c);
          if (g_pseen_on) PseenVisit(c);
        }
      }  // v1.7.3; v1.12
    } else {  // all children done: this node's own work
      DWORD n = f->node;
      bool did = false;
      if (!dry && IsActive(n)) {
        g_active++;
        if (g_census_on) {
          g_actual.push_back(n);  // v1.6: active at the moment of its own work
          RelAddActive(n, sp);
          if (g_diag_on) {  // v1.7.5: diagnostics only in CACHE-COMPARE
            DWORD wp = sp >= 2 ? g_stack[sp - 2].node
                               : 0;  // v1.7.1: parent as the walk sees it
            DWORD pp = GameDword(n + 0x18);
            if (pp != wp) {
              g_cen_parent_mismatches++;
              g_tot_parent_mismatches++;
              if (g_parent_details < 50) {
                g_parent_details++;
                Log(g_cache_log,
                    "PARENT-MISMATCH frame %lu: node %08lX +18 %08lX walk "
                    "parent %08lX depth %d root %08lX owner %08lX\n",
                    g_frame_no, n, pp, wp, sp - 1, g_cur_root,
                    GameDword(n + 0x1C));
              }
            }
          }
        }
        unsigned __int64 t0 =
            __rdtsc();  // v1.3.1: time the game's per-node work
        CallSelf(n);
        g_self_ticks += __rdtsc() - t0;
        did = true;
      }
      sp--;
      if (sp > 0) {
        Frame* p = &g_stack[sp - 1];
        p->child = GameDword(
            p->child);  // next sibling, read after the subtree finished
      }
      if (did && g_census_on) {  // v1.7: resume point / sampled check
        if (g_walk_dirty_new && g_resume_idx < 0) {
          g_resume_idx = (long)g_actual.size();
          if (g_diag_on) StackCheck(n, sp, "resume");
        } else if (g_diag_on && g_stack_sample_at &&
                   (g_active % g_stack_sample_at) ==
                       0) {  // v1.7.1: every 1000th
          StackCheck(n, sp, "sample");
        }
      }
    }
  }
}

// v1.7.5: resume a full walk right after cached node n's own work, inside root
// `root`. The stack is rebuilt from n's parent chain (+0x18), as validated by
// StackCheck.
static bool WalkResume(DWORD n, DWORD root) {
  int k = 0;
  DWORD x = n;
  while (x != root) {
    DWORD p = GameDword(x + 0x18);
    if (!p || k >= kMaxDepth) return false;
    g_chain[k++] = p;
    x = p;
  }
  for (int j = 0; j < k; j++) {
    g_stack[j].node = g_chain[k - 1 - j];
    g_stack[j].child = (j == k - 1) ? GameDword(n) : g_chain[k - 2 - j];
  }
  WalkLoop(k, false);
  return true;
}

// v1.7.6: the cache lines of a node that the per-node work and the pose code
// use (Ghidra).
static DWORD g_pf_dist =
    6;  // v1.9.7: prefetch distance in nodes (1.7.6-1.9.6: 6)
static inline void PrefetchNode(DWORD n) {
  const char* p = (const char*)n;
  _mm_prefetch(p + 0x000, _MM_HINT_T0);
  _mm_prefetch(p + 0x040, _MM_HINT_T0);
  _mm_prefetch(p + 0x100, _MM_HINT_T0);
  _mm_prefetch(p + 0x140, _MM_HINT_T0);
  _mm_prefetch(p + 0x1C0, _MM_HINT_T0);
  _mm_prefetch(p + 0x200, _MM_HINT_T0);
  _mm_prefetch(p + 0x240, _MM_HINT_T0);
}

// v1.9.1: prefetch the key data a node's pose code will read (addresses from
// its hint slot)
struct KeyHint;
static inline void PrefetchKeys(const KeyHint* h);
// v1.7.5: one root of a cached frame. Returns false if this root must be walked
// in full.
// ---------------------------------------------------------------------------
// v1.9: keyframe search hints
// ---------------------------------------------------------------------------
static const DWORD kAddrKeysearch = 0x00497390;
static const DWORD kKeySites[3] = {0x0048E5D4, 0x0048E798,
                                   0x0048E9A0};  // call 0x497390
static const BYTE kSigKeysearch[] = {0x83, 0xC1, 0xFF, 0x53, 0x8B, 0x5C,
                                     0x24, 0x08, 0x8D, 0x04, 0x89, 0x56,
                                     0xC1, 0xE0, 0x04, 0x33, 0xF6};
static KeyHint*
    g_hint_cur;        // slot of the node being worked on (cached frames only)
static bool g_key_ok;  // call sites redirected
static int g_key_fast = 1;  // v1.9.1: 1 = Fast (slots, hint and/or prefetch), 0
                            // = game's search only
static int g_key_hint = 1;  // use the hint index (when Fast)
static int g_key_prefetch = 1;  // v1.9.1: prefetch key data ahead (when Fast)
static int g_key_compare;  // 1 = run both, count differences, return the game's
static DWORD g_ks_calls, g_ks_no_slot, g_ks_hit_same, g_ks_hit_next, g_ks_miss,
    g_ks_cmp, g_ks_cmp_bad;  // per window
static ULONGLONG g_tot_ks_calls, g_tot_ks_hit, g_tot_ks_miss, g_tot_ks_cmp,
    g_tot_ks_cmp_bad;
static int g_ks_details;

// The game's own search, called exactly as the game calls it (ECX = count, EDI
// = time, array on stack).
// clang-format off
__declspec(naked) static int __cdecl OrigKeySearch(int /*n*/, const int* /*keys*/, int /*t*/)
{
    __asm {
        push edi
        mov  ecx, [esp + 8]
        mov  eax, [esp + 12]
        mov  edi, [esp + 16]
        push eax
        mov  eax, kAddrKeysearch
        call eax
        add  esp, 4
        pop  edi
        ret
    }
}
// clang-format on
static __forceinline int KeyTime(const int* a, int i) {
  return a[i * 20];
}  // key i's time (keys are 0x50 bytes)
// Accept index i only if it is the answer by definition (see header). Under
// non-decreasing key times this is the index the binary search returns.
static inline bool KeyFits(const int* a, int n, int i, int t) {
  if (i < 0 || i > n - 1) return false;
  if (i == n - 1) return t >= KeyTime(a, i);
  return KeyTime(a, i) < t && t < KeyTime(a, i + 1);
}
// v1.9.1: record the path record and the last-key addresses FUN_0048D760 reads
static void SlotRecord(KeyHint* h, const int* rec) {
  h->rec = rec;
  h->last[0] = rec[0] ? (const char*)rec[1] + rec[0] * 0x50 - 0x50 : 0;
  h->last[1] = rec[2] ? (const char*)rec[3] + rec[2] * 0x50 - 0x50 : 0;
  h->last[2] = rec[4] ? (const char*)rec[5] + rec[4] * 0x50 - 0x50 : 0;
  h->last[3] = rec[6] ? (const char*)rec[7] + rec[6] * 0x0C - 0x0C : 0;
  h->last[4] = rec[8] ? (const char*)rec[9] + rec[8] * 0x14 - 0x14 : 0;
  h->last[5] = rec[10] ? (const char*)rec[11] + rec[10] * 0x0C - 0x0C : 0;
}
// Replacement for the game's binary key search (0x497390) at the three
// ScenePose call sites. Tries last frame's index i, then i+1, accepting one
// only if KeyFits proves it is the answer; otherwise runs the game's search. In
// KeyCompare mode both run and the game's answer wins. n = key count, a = key
// array, t = time, ch = channel 0-2, rec = ScenePose path record.
static int __cdecl KeySearchC(int n, const int* a, int t, int ch,
                              const int* rec) {
  g_ks_calls++;
  KeyHint* h = g_hint_cur;
  if (!h || !g_key_fast) {
    g_ks_no_slot++;
    return OrigKeySearch(n, a, t);
  }
  if (h->rec != rec) SlotRecord(h, rec);
  int r = -1;
  if (g_key_hint && h->arr[ch] == a) {
    int i = h->idx[ch];
    if (KeyFits(a, n, i, t)) {
      r = i;
      g_ks_hit_same++;
    } else if (KeyFits(a, n, i + 1, t)) {
      r = i + 1;
      g_ks_hit_next++;
    }
  }
  if (r < 0) {
    g_ks_miss++;
    r = OrigKeySearch(n, a, t);
  } else if (g_key_compare) {
    int o = OrigKeySearch(n, a, t);
    g_ks_cmp++;
    if (o != r) {
      g_ks_cmp_bad++;
      if (g_ks_details < 100) {
        g_ks_details++;
        Log(g_cache_log,
            "KEY-MISMATCH frame %lu channel %d keys %08lX n %d t %d: hint %d, "
            "game %d\n",
            g_frame_no, ch, (DWORD)a, n, t, r, o);
      }
      r = o;  // the game's answer wins
    }
  }
  h->arr[ch] = a;
  h->idx[ch] = r;
  return r;
}
// At all three call sites EAX holds ScenePose's path record (v1.9.1: passed on
// as 'rec').
// clang-format off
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
// clang-format on
KEY_STUB(0)
KEY_STUB(1)
KEY_STUB(2)
static void* const kKeyStubs[3] = {(void*)&KeyStub0, (void*)&KeyStub1,
                                   (void*)&KeyStub2};

// v1.9.4: millisecond event loop increment (see header)
static const DWORD kAddrMsinc = 0x0048FD45;
static const int kStealMsinc = 13;
static const BYTE kSigMsinc[13] = {0x83, 0xC3, 0x01, 0x3B, 0x5C, 0x24, 0x10,
                                   0x0F, 0x8C, 0x0E, 0xFF, 0xFF, 0xFF};
static DWORD g_ms_loop_top = 0x0048FC60, g_ms_loop_exit = 0x0048FD52;
static bool g_ms_ok;
static int g_ms_fast = 1;
static DWORD g_ms_steps,
    g_ms_skipped;  // per window: increments taken, milliseconds skipped
static ULONGLONG g_tot_ms_steps, g_tot_ms_skipped;

// v1.9.5: timestamps around the transform pass (see header)
static const DWORD kAddrTf0 = 0x004729B9, kAddrTf1 = 0x004729EC;
static const BYTE kSigTf0[5] = {0xA1, 0x4C, 0x46, 0x60,
                                0x00};  // mov eax,[0x60464C]
static const BYTE kSigTf1[5] = {0x8B, 0x50, 0x18, 0x39,
                                0x1A};  // mov edx,[eax+18h] / cmp [edx],ebx
static DWORD g_tf_back0 = 0x004729BE, g_tf_back1 = 0x004729F1;
static bool g_tf_ok;
static DWORD g_tf_t0_lo, g_tf_t0_hi, g_tf_sum_lo, g_tf_sum_hi, g_tf_calls;
// HOOK CONTRACT  0x4729B9 (start of the transform pass), entered by a 5-byte
// jmp.
//   Saves the TSC in g_tf_t0; preserves EAX / EDX; re-executes the displaced
//   "mov eax,[0x60464C]" and jumps back to 0x4729BE. Signature: kSigTf0.
// clang-format off
__declspec(naked) static void Hook_Tf0(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        mov  g_tf_t0_lo, eax
        mov  g_tf_t0_hi, edx
        pop  eax
        pop  edx
        mov  eax, dword ptr ds:[0x0060464C]   // displaced instruction
        jmp  dword ptr [g_tf_back0]
    }
}
// clang-format on
// HOOK CONTRACT  0x4729EC (end of the transform pass), entered by a 5-byte jmp.
//   Adds the elapsed TSC to g_tf_sum; preserves EAX / EDX; re-executes "mov
//   edx,[eax+18h] / cmp [edx],ebx" and jumps to 0x4729F1 with the flags of that
//   cmp intact. Signature: kSigTf1.
// clang-format off
__declspec(naked) static void Hook_Tf1(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        sub  eax, g_tf_t0_lo
        sbb  edx, g_tf_t0_hi
        add  g_tf_sum_lo, eax
        adc  g_tf_sum_hi, edx
        inc  g_tf_calls
        pop  eax
        pop  edx
        mov  edx, [eax + 0x18]                 // displaced instructions
        cmp  [edx], ebx
        jmp  dword ptr [g_tf_back1]             // flags of the cmp go to the je at 0x4729F1
    }
}
// clang-format on
// HOOK CONTRACT  0x48FD45 (13-byte increment of the per-millisecond event
// loop), entered by a jmp.
//   In: EBX = current millisecond i, [esp+10h] = loop end (the game's own frame
//   layout). Fast: steps EBX straight to the next j with j % 33 == 1 (the only
//   ms where the game acts) and jumps to the loop top 0x48FC60, or to the exit
//   0x48FD52 at the end. Original: i + 1, same exits. Uses EAX / EDX (dead at
//   this point in the game's code); ECX preserved. Signature: kSigMsinc.
// clang-format off
__declspec(naked) static void Hook_MsInc(void)
{
    __asm {
        cmp  g_ms_fast, 0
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
        add  g_ms_skipped, edx
        inc  g_ms_steps
        cmp  eax, [esp + 0x10]              // the loop's end, read as the game reads it
        jge  done
        mov  ebx, eax
        jmp  dword ptr [g_ms_loop_top]
    done:
        jmp  dword ptr [g_ms_loop_exit]       // 0x48FD52 reloads EBX and EDI
    orig:
        inc  g_ms_steps
        add  ebx, 1
        cmp  ebx, [esp + 0x10]
        jl   top
        jmp  dword ptr [g_ms_loop_exit]
    top:
        jmp  dword ptr [g_ms_loop_top]
    }
}
// clang-format on
// Prefetches the key data a node's pose code will read next, using last frame's
// addresses from its hint slot: the path record, keys i and i+1 of channels
// 0-2, and the 6 last keys.
static inline void PrefetchKeys(const KeyHint* h) {
  if (!h->rec) return;
  const char* r = (const char*)h->rec;
  _mm_prefetch(r, _MM_HINT_T0);
  _mm_prefetch(r + 0x57, _MM_HINT_T0);  // record may span 2 lines
  for (int ch = 0; ch < 3; ch++) {
    if (!h->arr[ch]) continue;
    const char* k = (const char*)h->arr[ch] +
                    h->idx[ch] * 0x50;  // keys i and i+1: 160 bytes
    _mm_prefetch(k, _MM_HINT_T0);
    _mm_prefetch(k + 0x40, _MM_HINT_T0);
    _mm_prefetch(k + 0x80, _MM_HINT_T0);
    _mm_prefetch(k + 0x9F, _MM_HINT_T0);
  }
  for (int j = 0; j < 6; j++)
    if (h->last[j]) _mm_prefetch(h->last[j], _MM_HINT_T0);
}
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n);
// True if the call site still holds "call 0x497390" (E8 + rel32): signature
// check for KeyStub.
static bool KeySiteMatches(DWORD site) {
  BYTE sig[5];
  sig[0] = 0xE8;
  *(DWORD*)(sig + 1) = kAddrKeysearch - (site + 5);
  return BytesMatch(site, sig, 5);
}
// Points an existing 5-byte call instruction at a new target (the E8 opcode is
// kept).
static bool WriteCall(DWORD site, DWORD target) {
  DWORD old;
  if (!VirtualProtect((void*)site, 5, PAGE_EXECUTE_READWRITE, &old))
    return false;
  BYTE* p = (BYTE*)site;
  *(DWORD*)(p + 1) = target - (site + 5);  // the call opcode stays
  VirtualProtect((void*)site, 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)site, 5);
  return true;
}

// Cached-frame visit of one root: idle roots are ruled out by a direct compare
// or the bit filter; the expected root runs its cached nodes' work in order
// with prefetching ahead. Returns false if the root order differs from the
// cache (caller walks this root in full); a change during the walk resumes a
// full walk right after the current node (WalkResume).
static bool CachedRoot(DWORD node) {
  // v1.8.1: the next expected cached root is always in the relevant set (its
  // cached nodes and their ancestors were added by the same walk), so it needs
  // no lookup. Any other root: filter first, real lookup only on a filter hit.
  // Same result as 1.8's RelLookup(node).
  if (g_c_root_idx < g_croots.size() && g_croots[g_c_root_idx].root == node)
    g_tot_root_direct++;
  else {
    if (!FiltMaybe(node)) {
      g_tot_filt_skip++;
      return true;
    }  // certainly not relevant: all idle
    g_tot_filt_pass++;
    if (!RelLookup(node)) {
      g_tot_filt_false++;
      return true;
    }  // filter false positive
  }
  if (g_c_root_idx >= g_croots.size() || g_croots[g_c_root_idx].root != node) {
    g_cf_fallback = true;
    g_cf_root_fallbacks++;
    g_tot_cf_fallbacks++;  // root order changed
    return false;
  }
  const RootRec& r = g_croots[g_c_root_idx++];
  const DWORD* c = &g_cache[0];
  const bool pf = g_has_sse;  // prefetch is an SSE instruction
  const bool pk =
      pf && g_key_ok && g_key_fast && g_key_prefetch && g_hints.size() >= r.e;
  if (pf)  // v1.7.6: warm the first few nodes
    for (DWORD k = r.b; k < r.e && k < r.b + g_pf_dist;
         k++) {  // v1.9.7: distance setting
      PrefetchNode(c[k]);
      if (pk) PrefetchKeys(&g_hints[k]);
    }
  for (DWORD i = r.b; i < r.e; i++) {
    if (pf && i + g_pf_dist < r.e) {   // v1.9.7: distance setting
      PrefetchNode(c[i + g_pf_dist]);  // v1.7.6: all lines the work uses
      if (pk)
        PrefetchKeys(&g_hints[i + g_pf_dist]);  // v1.9.1: and its key data
    }
    DWORD n = c[i];
    g_visits++;
    if (!IsActive(n)) continue;
    g_active++;
    g_hint_cur = (i < g_hints.size()) ? &g_hints[i] : 0;
    CallSelf(n);  // v1.7.6: no per-node timer here
    g_hint_cur = 0;
    if (g_walk_dirty_new) {  // a change during the walk: resume in full
      g_cf_fallback = true;
      g_cf_resumes++;
      g_tot_cf_resumes++;
      if (!WalkResume(n, node)) {
        g_cf_chain_fails++;
        g_cache_broken = true;
        Log(g_cache_log,
            "CACHE OFF frame %lu: parent chain of %08lX did not reach root "
            "%08lX during a resume\n",
            g_frame_no, n, node);
      }
      return true;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
// v1.2: records a nested visit of the original walk (COMPARE), pre-order, at
// entry
static void __cdecl RecordNested(DWORD node) {
  g_live_visits++;
  if (IsActive(node)) g_live.push_back(node);
}

// v1.2: every top-level call from the driver lands here
static void __cdecl TopLevelVisit(DWORD node) {
  int mode = g_frame_mode;
  g_in_walk = 1;
  if (mode == kModeReplacement || mode == kModeCached) {  // v1.7.5: + CACHED
    g_cur_root = node;
    if (g_frame_cached && !g_cf_fallback && CachedRoot(node)) {
      g_in_walk = 0;
      return;
    }
    size_t b = g_actual.size();
    Walk(node, false);
    if (g_census_on) {  // v1.7.5: per-root record for the cache / the check
      size_t e = g_actual.size();
      bool rel = g_rel_valid && RelLookup(node) != 0;
      if (e > b || rel) {
        RootRec rr = {node,        (DWORD)b,        (DWORD)e,
                      rel,         g_in_loose != 0, (BYTE)g_root_list,
                      g_root_scene};
        g_frame_roots.push_back(rr);
      }
    }
    g_in_walk = 0;
    return;
  }
  if (mode == kModeCompare) {
    g_dry.clear();
    g_live.clear();
    g_dry_visits = g_live_visits = 0;
    g_dry_aborted = false;
    Walk(node, true);
    g_recording = 1;
    RecordNested(node);  // the top-level node itself
  }
  g_visits++;  // the top-level node (nested ones are counted in Hook_Visit)
  CallOriginal(node);  // the game's own walk, unchanged
  g_recording = 0;
  g_in_walk = 0;

  if (mode == kModeCompare) {
    if (g_dry_aborted) {
      g_cmp_skipped++;
      return;
    }
    bool same = g_dry_visits == g_live_visits && g_dry.size() == g_live.size();
    size_t first_diff = (size_t)-1;
    if (same) {
      for (size_t i = 0; i < g_dry.size(); i++)
        if (g_dry[i] != g_live[i]) {
          same = false;
          first_diff = i;
          break;
        }
    }
    if (!same) {
      g_cmp_mismatch_frames++;
      if (g_mismatch_details < (DWORD)g_max_mismatch_details) {
        g_mismatch_details++;
        Log(g_cmp_log,
            "frame %lu root %08lX: visits new=%ld orig=%ld, active new=%u "
            "orig=%u, first difference at #%d (new %08lX, orig %08lX)\n",
            g_frame_no, node, g_dry_visits, g_live_visits,
            (unsigned)g_dry.size(), (unsigned)g_live.size(), (int)first_diff,
            first_diff != (size_t)-1 ? g_dry[first_diff] : 0,
            first_diff != (size_t)-1 ? g_live[first_diff] : 0);
      }
    }
    g_active += (LONG)g_live.size();
  }
}

// v1.9.8: call the visit at 0x48FB50 exactly as the driver does (ECX = node, no
// stack arguments)
// clang-format off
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
// clang-format on
static const DWORD kAddrLoose = 0x0048FE05;
static const BYTE kSigLoose[15] = {0x74, 0x13, 0x8B, 0xCE, 0xE8,
                                   0x42, 0xFD, 0xFF, 0xFF, 0x8B,
                                   0x36, 0x39, 0x1E, 0x75, 0xF3};
static DWORD g_loose_exit = 0x0048FE14;
static bool g_loose_ok;
static int g_loose_skip =
    1;  // v1.9.9: skip mode 2 = loose + scenes, 1 = loose only, 0 = off
static DWORD g_scene_visits;  // v1.9.9: per window
static ULONGLONG g_tot_scene_visits;
static DWORD g_loose_visits;  // per window: loose-list visits made (both paths)
static ULONGLONG g_tot_loose_visits;
// Replaces the driver's loop over the loose-node list (manager +0x28). Cached
// frames visit only the cached roots marked loose, in order; full frames walk
// the list exactly like the game. If a cached root falls back to full walking,
// the rest of the list is walked from there.
static void __cdecl LooseLoopC(
    DWORD x)  // x: node to start at (the list ends at the node whose next is 0)
{
  g_root_list = 1;
  g_root_scene = 0;
  if (g_loose_skip && g_frame_cached && !g_cf_fallback) {
    while (g_c_root_idx < g_croots.size() && g_croots[g_c_root_idx].loose) {
      DWORD n = g_croots[g_c_root_idx].root;
      g_loose_visits++;
      CallVisitTop(n);      // -> TopLevelVisit -> CachedRoot
      if (g_cf_fallback) {  // full walking from here: resume the list after n
        g_in_loose = 1;
        for (DWORD y = *(volatile DWORD*)n; *(volatile DWORD*)y;
             y = *(volatile DWORD*)y) {
          g_loose_visits++;
          CallVisitTop(y);
        }
        g_in_loose = 0;
        g_root_list = 0;
        return;
      }
    }
    g_root_list = 0;
    return;
  }
  g_in_loose = 1;
  for (; *(volatile DWORD*)x; x = *(volatile DWORD*)x) {
    g_loose_visits++;
    CallVisitTop(x);
  }
  g_in_loose = 0;
  g_root_list = 0;
}

// v1.9.9: the scene lists (0x48FE1A-0x48FE5A): for each scene, roots at +8,
// then at +0x1C
static const DWORD kAddrScenes = 0x0048FE1A;
// clang-format off
static const BYTE  kSigScenes[71] = { 0x8B,0x0D,0x4C,0x46,0x60,0x00,0x8B,0x79,0x18,0x83,0x3F,0x00,0x74,0x39,0x8B,0x77,0x08,
    0x83,0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x19,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x77,0x1C,0x83,
    0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x03,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x3F,0x83,0x3F,0x00,
    0x75,0xCD,0x8B,0x1D,0x08,0x47,0x60,0x00 };
// clang-format on
static DWORD g_scenes_exit =
    0x0048FE5B;  // mov ebx,[0x604708], then the 0x1000 list
static bool g_scenes_ok;
static void SceneListFull(DWORD scene, int list,
                          DWORD start)  // visit start .. end of that list
{
  g_root_list = list;
  g_root_scene = scene;
  for (DWORD y = start; *(volatile DWORD*)y; y = *(volatile DWORD*)y) {
    g_scene_visits++;
    CallVisitTop(y);
  }
}
static void ScenesFullFrom(DWORD scene)  // this scene and all after it, in full
{
  for (; *(volatile DWORD*)scene; scene = *(volatile DWORD*)scene) {
    SceneListFull(scene, 2, *(volatile DWORD*)(scene + 0x08));
    SceneListFull(scene, 3, *(volatile DWORD*)(scene + 0x1C));
  }
}
// Replaces the driver's loop over every scene's root lists (+8, then +0x1C).
// Same scheme as LooseLoopC: cached frames visit only cached scene roots; a
// fallback continues the full walk exactly where the game would be (rest of
// this list, the scene's other list, later scenes).
static void __cdecl SceneLoopC(void) {
  DWORD first = *(volatile DWORD*)(*(volatile DWORD*)0x0060464C + 0x18);
  if (g_loose_skip >= 2 && g_frame_cached && !g_cf_fallback) {
    while (g_c_root_idx < g_croots.size()) {
      const RootRec r = g_croots[g_c_root_idx];
      if (r.list != 2 && r.list != 3)
        break;  // not from a scene list: leave it to the end check
      g_root_list = r.list;
      g_root_scene = r.scene;
      g_scene_visits++;
      CallVisitTop(r.root);  // -> TopLevelVisit -> CachedRoot
      if (g_cf_fallback) {   // continue in full exactly where the game would be
        SceneListFull(r.scene, r.list, *(volatile DWORD*)r.root);
        if (r.list == 2)
          SceneListFull(r.scene, 3, *(volatile DWORD*)(r.scene + 0x1C));
        ScenesFullFrom(*(volatile DWORD*)r.scene);
        g_root_list = 0;
        return;
      }
    }
    g_root_list = 0;
    return;
  }
  ScenesFullFrom(first);
  g_root_list = 0;
}
// HOOK CONTRACT  0x48FE1A (driver's scene-list loops), entered by a jmp. pushad
// / popad keep
//   every register; SceneLoopC does the visits; continues at 0x48FE5B.
//   Signature: kSigScenes.
// clang-format off
__declspec(naked) static void Hook_Scenes(void)   // at 0x48FE1A
{
    __asm {
        pushad
        call SceneLoopC
        popad
        jmp  dword ptr [g_scenes_exit]
    }
}
// clang-format on
// HOOK CONTRACT  0x48FE07 (driver's loose-list loop), entered by a jmp. In: ESI
// = first node.
//   pushad / popad keep every register; LooseLoopC does the visits; continues
//   at 0x48FE14. Signature: kSigLoose.
// clang-format off
__declspec(naked) static void Hook_Loose(void)   // at 0x48FE07; ESI = node to visit next
{
    __asm {
        pushad
        push esi
        call LooseLoopC
        add  esp, 4
        popad
        jmp  dword ptr [g_loose_exit]   // 0x48FE14: mov ebx,[0x604708] and the scene lists
    }
}
// clang-format on
// HOOK CONTRACT  0x48FB50 (per-node visit, thiscall ECX = node), entered by a
// jmp at its start.
//   Top-level calls from the driver (g_in_walk == 0) go to TopLevelVisit, which
//   may walk the subtree itself; nested calls (inside the game's own recursion)
//   are counted, recorded in COMPARE, and continue in the original code through
//   the trampoline. Flags and registers are preserved where the original code
//   needs them. Signature: kSigVisit.
// clang-format off
__declspec(naked) static void Hook_Visit(void)
{
    __asm {
        cmp  dword ptr [g_in_walk], 0              ; v1.2: top-level call from the driver?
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
        jmp  dword ptr [g_tramp_visit]
    }
}
// clang-format on

// ===========================================================================
// v1.5: rotation math path + speech (the 1.4 lab code was here; see 1.4 folder)
// ===========================================================================
static const DWORD kAddrSlerp = 0x004F2240;
// sub esp,4Ch / fild [esp+50h] / push ebx / fld [0x564AF0] / fmul st(1),st
// clang-format off
static const BYTE  kSigSlerp[] = { 0x83,0xEC,0x4C, 0xDB,0x44,0x24,0x50, 0x53,
                                   0xD9,0x05,0xF0,0x4A,0x56,0x00, 0xDC,0xC9 };
// clang-format on
static const int kStealSlerp =
    7;  // sub esp,4Ch + fild [esp+50h] (stack-relative)

enum {
  kMathX87 = 0,
  kMathExact = 1,
  kMathSse2 = 2,
  kMathAvx = 3,
  kMathAuto = 4
};
static const char* kMathNames[] = {"x87", "Exact", "SSE2", "AVX", "Auto"};
static const char* kMathSpoken[] = {"x 87", "Exact", "S S E 2", "A V X",
                                    "Auto"};
static const char* kWalkSpoken[] = {"Original", "Compare", "Replacement",
                                    "Cached"};

static DWORD g_tramp_slerp;
static bool g_math_ok;               // slerp hooked
static int g_math_path = kMathAuto;  // requested path (may be kMathAuto)
static volatile LONG g_math_active =
    kMathX87;                   // path the hook uses (never kMathAuto)
static int g_math_compare = 1;  // requested compare setting
static volatile LONG g_math_compare_active;  // what the hook uses
static volatile LONG g_slerp_calls;          // calls since the last driver call
static ULONGLONG g_slerp_sum;
static DWORD g_slerp_frames;
static ULONGLONG g_mc_calls, g_mc_diff_values, g_mc_over1;
static LONG g_mc_max_diff;
static bool g_has_sse2, g_has_sse3, g_has_sse41, g_has_sse42, g_has_avx,
    g_has_fma, g_has_avx2, g_has_avx512_f, g_os_avx;
static bool g_hotkey3_down, g_hotkey4_down;
static int g_voice = 1;

// Reads CPUID / XGETBV once at start: SSE..AVX-512 flags and whether Windows
// saves AVX state. Every SIMD path and every prefetch is gated on these flags.
static void DetectCpu(void) {
  int r[4];
  __cpuid(r, 0);
  int max_leaf = r[0];
  __cpuid(r, 1);
  g_has_sse = ((r[3] >> 25) & 1) != 0;
  g_has_sse2 = ((r[3] >> 26) & 1) != 0;
  g_has_sse3 = (r[2] & 1) != 0;
  g_has_fma = ((r[2] >> 12) & 1) != 0;
  g_has_sse41 = ((r[2] >> 19) & 1) != 0;
  g_has_sse42 = ((r[2] >> 20) & 1) != 0;
  bool osxsave = ((r[2] >> 27) & 1) != 0;
  g_has_avx = ((r[2] >> 28) & 1) != 0;
  if (max_leaf >= 7) {
    __cpuidex(r, 7, 0);
    g_has_avx2 = ((r[1] >> 5) & 1) != 0;
    g_has_avx512_f = ((r[1] >> 16) & 1) != 0;
  }
  g_os_avx =
      osxsave && ((_xgetbv(0) & 6) == 6);  // Windows saves the AVX registers
}

static bool PathAvailable(int p) {
  switch (p) {
    case kMathX87:
    case kMathExact:
    case kMathAuto:
      return true;
    case kMathSse2:
      return g_has_sse2;
    case kMathAvx:
      return g_has_avx && g_has_avx2 && g_has_fma && g_os_avx;
  }
  return false;
}
static int ResolvePath(int p)  // Auto: AVX+FMA, else SSE2, else the game's x87
{
  if (p != kMathAuto) return PathAvailable(p) ? p : kMathX87;
  if (PathAvailable(kMathAvx)) return kMathAvx;
  if (PathAvailable(kMathSse2)) return kMathSse2;
  return kMathX87;
}

// Calls the game's own rotation interpolation (via the trampoline) with its
// register convention: EDI = A, ECX = B, ESI = result buffer, t on the stack
// (caller pops).
__declspec(noinline) static void CallOrigSlerp(const int* a, const int* b,
                                               int* result, int t) {
  // clang-format off
    __asm {
        push esi
        push edi
        push ebx
        mov  edi, a
        mov  ecx, b
        mov  esi, result
        push t
        call dword ptr [g_tramp_slerp]
        add  esp, 4
        pop  ebx
        pop  edi
        pop  esi
    }
  // clang-format on
}

// Runs one of our rotation-maths implementations (AVX+FMA, SSE2, or the
// bit-exact C port).
static inline void RunPath(int p, const int* a, const int* b, int t, int* out) {
  if (p == kMathAvx)
    Slerp1_AVXFMA(a, b, t, out);
  else if (p == kMathSse2)
    Slerp1_SSE2(a, b, t, out);
  else
    Slerp1_PortX87(a, b, t, out);  // kMathExact
}

static void __cdecl MathDispatch(const int* a, const int* b, int t, int* out) {
  int p = g_math_active;
  if (g_math_compare_active) {
    int fast[4];
    RunPath(p, a, b, t, fast);  // inputs fully read before anything is written
    CallOrigSlerp(a, b, out,
                  t);  // the game's own result is the one the game gets
    g_mc_calls++;
    for (int k = 0; k < 4; k++) {
      LONG d = fast[k] - out[k];
      if (d < 0) d = -d;
      if (d) {
        g_mc_diff_values++;
        if (d > 1) g_mc_over1++;
        if (d > g_mc_max_diff) g_mc_max_diff = d;
      }
    }
    return;
  }
  RunPath(p, a, b, t, out);
}

// Entry: [esp]=return, [esp+4]=t (caller pops), EDI=A, ECX=B, ESI=out.
// clang-format off
__declspec(naked) static void Hook_Slerp(void)
{
    __asm {
        add  dword ptr [g_slerp_calls], 1
        cmp  dword ptr [g_math_active], 0      ; kMathX87: the game's own function
        jne  ours
        jmp  dword ptr [g_tramp_slerp]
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
// clang-format on

// --- speech: a background thread owns the SAPI voice; Announce() never blocks
// ---
static HANDLE g_speech_event;
static CRITICAL_SECTION g_speech_cs;
constexpr int kSpeechChars = 512;  // v1.18.1: was 200 (see Announce)
static wchar_t g_speech_text[kSpeechChars];
static volatile LONG g_speech_state;  // 0 starting, 1 ready, -1 unavailable

static DWORD WINAPI SpeechThread(LPVOID) {
  if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) {
    g_speech_state = -1;
    return 0;
  }
  ISpVoice* v = NULL;
  if (FAILED(CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_ALL, IID_ISpVoice,
                              (void**)&v)) ||
      !v) {
    g_speech_state = -1;
    CoUninitialize();
    return 0;
  }
  g_speech_state = 1;
  for (;;) {
    WaitForSingleObject(g_speech_event, INFINITE);
    wchar_t txt[kSpeechChars];
    EnterCriticalSection(&g_speech_cs);
    wcsncpy_s(txt, kSpeechChars, g_speech_text,
              _TRUNCATE);  // v1.18.1: never fails
    LeaveCriticalSection(&g_speech_cs);
    v->Speak(txt, SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML,
             NULL);  // newest replaces older
  }
}

static DWORD WINAPI
BeepThread(LPVOID p)  // fallback when speech is off or unavailable
{
  int kind = (int)(INT_PTR)p;  // 0..2 walk modes, 10 = math change
  if (kind == kModeReplacement)
    Beep(1200, 180);
  else if (kind == kModeOriginal)
    Beep(500, 180);
  else if (kind == kModeCompare) {
    Beep(800, 120);
    Sleep(60);
    Beep(800, 120);
  } else {
    Beep(900, 70);
    Sleep(40);
    Beep(900, 70);
    Sleep(40);
    Beep(900, 70);
  }
  return 0;
}

// Speaks a short status line on the speech thread (never blocks the game), or
// beeps if speech is off or unavailable. The text is cut to fit the speech
// buffer (see the 1.18.1 crash).
static void Announce(const char* text, int beep_kind) {
  if (g_voice && g_speech_event && g_speech_state >= 0) {
    EnterCriticalSection(&g_speech_cs);
    // v1.18.1 fix: 1.18.1's first build crashed at injection (c0000409, invalid
    // parameter): its longer "ready" line (over 200 characters) did not fit,
    // MultiByteToWideChar wrote no ending zero, and wcscpy_s in the speech
    // thread stopped the process. Now the text is cut to fit first and the
    // buffer always ends in a zero.
    char cut[kSpeechChars];
    _snprintf_s(cut, sizeof(cut), _TRUNCATE, "%s", text);
    if (!MultiByteToWideChar(CP_ACP, 0, cut, -1, g_speech_text, kSpeechChars))
      g_speech_text[0] = 0;
    g_speech_text[kSpeechChars - 1] = 0;
    LeaveCriticalSection(&g_speech_cs);
    SetEvent(g_speech_event);
  } else {
    HANDLE h =
        CreateThread(NULL, 0, BeepThread, (LPVOID)(INT_PTR)beep_kind, 0, NULL);
    if (h) CloseHandle(h);
  }
}

// Builds the spoken description of the current rotation-maths path ("Math:
// Auto, A V X").
static void MathSpoken(char* buf, size_t n) {
  if (g_math_path == kMathAuto)
    _snprintf_s(buf, n, _TRUNCATE, "Math: Auto, %s",
                kMathSpoken[g_math_active]);
  else
    _snprintf_s(buf, n, _TRUNCATE, "Math: %s", kMathSpoken[g_math_path]);
}

typedef void(__cdecl* DriverFn)(void);

// ===========================================================================
// v1.6/v1.7: change hooks. v1.7: each call is checked against a rule (see
// DESIGN.md section 2) and marks the cache dirty only if it can change the
// cached list; then the game's own code runs, unchanged.
// ===========================================================================
constexpr int kNumChg = 18;  // v1.7.3: + ListSort
enum {
  kRuleNever,
  kRuleAlways,
  kRuleNotCached,
  kRuleRelevant,
  kRuleRootop,
  kRuleCreate
};  // v1.7 rules (+ v1.7.5 kRuleRootop, v1.10 kRuleCreate)
enum {
  kNodeInNone,
  kNodeInEsi,
  kNodeInEax,
  kNodeInEcx,
  kNodeInArg1
};  // v1.7 where the node is
static const char* kRuleNames[] = {"count only / special",
                                   "always",
                                   "if not cached",
                                   "if relevant",
                                   "if relevant non-root / pending",
                                   "new node active at walk (v1.10)"};
static volatile ULONG g_chg_calls[kNumChg];  // total calls since load
static volatile BYTE
    g_chg_dirty[kNumChg];  // said "dirty" since the last walk start
static volatile BYTE
    g_chg_called[kNumChg];  // v1.7: called at all since the last walk start
static volatile DWORD g_chg_caller[kNumChg];  // last return address seen
static DWORD g_chg_tramp[kNumChg];
static ULONGLONG
    g_chg_during_walk[kNumChg];  // calls made while the walk was running
static ULONGLONG
    g_chg_dirty_frames[kNumChg];  // census frames this hook made dirty
static ULONGLONG g_chg_relevant[kNumChg], g_chg_irrelevant[kNumChg];
static ULONG g_chg_window_base;  // total calls at the last log line
static ULONGLONG g_rel_window_base, g_irr_window_base;

static void __cdecl ChgCheck(int i, DWORD* r);

// v1.7 stub: save all registers, call ChgCheck(index, saved registers),
// restore, then jump to the game's code. Saved block (pushad): [0]EDI [1]ESI
// [2]EBP [3]ESP [4]EBX [5]EDX [6]ECX [7]EAX, then [8] return address, [9] first
// stack argument.
// clang-format off
#define CHG_STUB(IDX) __declspec(naked) static void ChgStub##IDX(void) { __asm { \
    __asm pushad \
    __asm mov  eax, esp \
    __asm push eax \
    __asm push IDX \
    __asm call ChgCheck \
    __asm add  esp, 8 \
    __asm popad \
    __asm jmp  dword ptr [g_chg_tramp + 4*IDX] } }
// clang-format on
CHG_STUB(2)
CHG_STUB(3)
CHG_STUB(4)
CHG_STUB(5) CHG_STUB(6) CHG_STUB(7) CHG_STUB(8) CHG_STUB(9) CHG_STUB(10)
    CHG_STUB(11) CHG_STUB(12) CHG_STUB(13) CHG_STUB(14) CHG_STUB(15)
        CHG_STUB(16)

    // HOOK CONTRACT  0x47D250 (per-object root-list sort, cdecl, one argument =
    // list header).
    //   Wrapper: SortPre, then the game's sort through the trampoline with the
    //   same argument, then SortPost; returns to the caller. Signature:
    //   kChgHooks[17].sig.
    static void Hook_ListSort(
        void);  // v1.7.3: defined after the relevant-set helpers
static void Hook_StartA(void);  // v1.7.4: wrappers, defined below
static void Hook_StartB(void);
struct ChgHook {
  DWORD addr;
  int steal;
  int rule;
  int loc;
  const char* name;
  void (*stub)(void);
  BYTE sig[16];
};
// steal = whole instructions, no relative branches (except 0x48A890: see
// MakeTramp48A890). Node locations from the disassembly / Ghidra (DESIGN.md
// section 2, R5).
// clang-format off
static const ChgHook kChgHooks[kNumChg] = {
 {0x0048F1E0,5,kRuleNever,     kNodeInEsi, "StartAnimA",     Hook_StartA,  {0x51,0x8B,0x44,0x24,0x08,0x53,0x55,0x8B,0xAE,0xE8,0x01,0x00,0x00,0x57,0x8B,0x38}},
 {0x0048F3E0,9,kRuleNever,     kNodeInEsi, "StartAnimB",     Hook_StartB,  {0x51,0x8B,0x0F,0x89,0x86,0x5C,0x02,0x00,0x00,0x6B,0xC0,0x58,0x89,0x8E,0x58,0x02}},
 {0x0048F460,6,kRuleNever,     kNodeInEsi, "StopAnim",       ChgStub2,  {0x8B,0x86,0xF4,0x01,0x00,0x00,0xA9,0x00,0x02,0x00,0x00,0x75,0x3E,0xA8,0x40,0x74}},
 {0x0048F730,7,kRuleAlways,    kNodeInArg1,"KeyframeEvent",  ChgStub3,  {0x6A,0xFF,0x68,0x20,0x02,0x53,0x00,0x64,0xA1,0x00,0x00,0x00,0x00,0x50,0x64,0x89}},
 {0x004875B0,5,kRuleCreate,    kNodeInNone,"NodeCreateA",    ChgStub4,  {0x51,0x53,0x55,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0x84,0xA2,0x08,0x00}},
 {0x00488E40,8,kRuleCreate,    kNodeInNone,"NodeCreateB",    ChgStub5,  {0x51,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0xF6,0x89,0x08,0x00,0x8B,0xF8}},
 {0x00489510,8,kRuleCreate,    kNodeInNone,"NodeCreateExt",  ChgStub6,  {0x53,0x56,0x57,0xBE,0x90,0x07,0x00,0x00,0x56,0xE8,0x26,0x83,0x08,0x00,0x8B,0xF8}},
 {0x0047A690,6,kRuleAlways,    kNodeInNone,"NodeClone",      ChgStub7,  {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0xA4,0x02,0x00,0x00,0x53,0x56,0x8B,0x75}},
 {0x0048A640,6,kRuleRootop,    kNodeInEax, "AttachToObjA",   ChgStub8,  {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x57,0x8B,0xF8,0x8B,0x47,0x1C,0x85,0xC0,0x74}},
 {0x0048A7C0,6,kRuleRelevant,  kNodeInEax, "AttachToParent", ChgStub9,  {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x08,0x50,0x8B,0xCE,0xE8,0x5E,0xFF}},
 {0x0048A840,6,kRuleRootop,    kNodeInEax, "AttachToObjB",   ChgStub10, {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x05,0xE8,0x41,0x00,0x00,0x00,0x8B}},
 {0x0048A730,6,kRuleRootop,    kNodeInEcx, "DetachFromObj",  ChgStub11, {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x8B,0xF1,0x39,0x5E,0x1C,0x57,0x75,0x72,0x83}},
 {0x0048A890,6,kRuleRootop,    kNodeInEsi, "DetachToLoose",  ChgStub12, {0xF6,0x40,0x18,0x01,0x74,0x35,0x8B,0x86,0x78,0x02,0x00,0x00,0x85,0xC0,0x74,0x24}},
 {0x00488480,6,kRuleRelevant,  kNodeInArg1,"NodeDestroy",    ChgStub13, {0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x51,0x53,0x8B,0x5D,0x08,0x8B,0x83,0xA8,0x01,0x00}},
 {0x00489680,6,kRuleRelevant,  kNodeInEax, "NodeDestroyExt", ChgStub14, {0x53,0x56,0x8B,0xF0,0x33,0xDB,0xF6,0x86,0xF4,0x01,0x00,0x00,0x40,0x57,0x74,0x39}},
 {0x0048A390,6,kRuleAlways,    kNodeInNone,"ObjectDestroy",  ChgStub15, {0x51,0x55,0x8B,0x6C,0x24,0x0C,0x8B,0x45,0x08,0x83,0x38,0x00,0x56,0x57,0x74,0x11}},
 {0x00416310,6,kRuleNever,     kNodeInNone,"SetLinkDirect",  ChgStub16, {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0x94,0x00,0x00,0x00,0x53,0x8B,0x5D,0x08}},
 // v1.7.3: wrapper hook (Hook_ListSort below); rule handled there
 {0x0047D250,5,kRuleNever,     kNodeInNone,"ListSort",       Hook_ListSort, {0x53,0x8B,0x5C,0x24,0x08,0x56,0x8B,0x33,0x33,0xC0,0x39,0x06,0x89,0x44,0x24,0x0C}},
};
// clang-format on
static bool g_chg_ok;  // all 17 hooked (all-or-nothing)

// v1.7.1: relevant set (RelTable, RelLookup, RebuildCache, InvalidateCache) is
// defined before the walker, which now builds it.

// v1.7.3: animation starts on nodes that are not cached: in the tree (visited
// by the last walk) or not, and a few samples followed up after the next walk.
static ULONGLONG g_start_in_tree, g_start_off_tree;
struct StartSampleRec {
  DWORD node, hook, caller, frame, in_tree;
};
static StartSampleRec g_ss[8];
static int g_ss_n, g_ss_logged;
// Records a few animation starts on non-cached nodes (and whether they were in
// the tree) for the follow-up check after the next walk (diagnostics, 1.7.3).
static void StartSample(DWORD node, int hook, DWORD caller) {
  bool in_tree = g_pend_mode_frame != 1 && g_tree_valid &&
                 TreeLookup(node);  // v1.12: not known in PendMode 1
  if (g_pend_mode_frame != 1) {
    if (in_tree)
      g_start_in_tree++;
    else
      g_start_off_tree++;
  }
  if (g_ss_logged < 60 && g_ss_n < 8) {
    StartSampleRec& s = g_ss[g_ss_n++];
    s.node = node;
    s.hook = hook;
    s.caller = caller;
    s.frame = g_frame_no;
    s.in_tree = in_tree;
  }
}

// v1.7.4: nodes that started an animation while not in the scene tree, with
// their parent chains. Attach / detach / destroy of one of them marks the cache
// dirty.
static RelTable g_pend;
static bool g_pend_all;  // overflow: treat every attach / detach as dirty
static DWORD g_pend_count;
static std::vector<DWORD>
    g_pend_list;  // v1.7.5: started nodes behind the set (for pruning)
static ULONGLONG g_start_stopped, g_start_cached, g_start_new;
static void PendChain(DWORD n);
static void PendAdd(DWORD n) {
  if (g_pend_all) return;
  if (g_pend_list.size() >= 65536) {
    g_pend_all = true;
    return;
  }
  g_pend_list.push_back(n);
  PendChain(n);
}
static void PendChain(DWORD n) {
  if (!g_pend.cur_gen) g_pend.cur_gen = 1;
  for (int d = 0; n && d < kMaxDepth; d++) {
    if (!RelInsert(&g_pend, n, 1)) break;
    n = GameDword(n + 0x18);
  }
  if (g_pend.count > kRelSize / 2) g_pend_all = true;
}
// Is node k in the pending set (animation started while not in the scene tree)?
// Overflow of the set makes every node count as pending (safe direction: more
// cache rebuilds).
static BYTE PendLookup(DWORD k) {
  if (g_pend_all) return 1;
  if (!g_pend.cur_gen) return 0;
  DWORD h = RelHash(k);
  for (;;) {
    if (g_pend.gen[h] != g_pend.cur_gen) return 0;
    if (g_pend.key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// v1.7.5: at every rebuild, drop pending nodes that are now in the scene tree
// (just walked) and rebuild the set (parent chains may have changed).
static BYTE TreeBuildLookup(DWORD k) {
  RelTable* t = g_tree_build;
  if (!t->valid) return 1;  // unknown: keep everything
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// At each cache rebuild: drops pending nodes the walk has now seen in the tree,
// keeps the rest (when unsure a node is kept), and rebuilds the set with fresh
// parent chains. In PendMode 2 the old and new methods are both evaluated and
// disagreements counted (pend_unsafe).
static void PendPrune(void) {
  if (g_pend_all) return;
  size_t w = 0;
  for (size_t i = 0; i < g_pend_list.size(); i++) {
    DWORD n = g_pend_list[i];
    bool keep;
    if (g_pend_mode_frame == 1)
      keep = !PseenWasSeen(n);
    else {
      keep = !TreeBuildLookup(n);  // 1.7.5 rule (modes 0, 2)
      if (g_pend_mode_frame == 2) {
        bool new_keep = !PseenWasSeen(n);
        if (keep && !new_keep) {
          g_pend_unsafe_win++;
          g_tot_pend_unsafe++;
        }
        if (!keep && new_keep) {
          g_pend_extra_win++;
          g_tot_pend_extra++;
        }
      }
    }
    if (keep)
      g_pend_list[w++] = n;
    else {
      g_pend_pruned_win++;
      g_tot_pend_pruned++;
    }
  }
  g_pend_list.resize(w);
  g_pend.cur_gen++;
  g_pend.count = 0;
  for (size_t i = 0; i < w; i++) PendChain(g_pend_list[i]);
}
static void PendForget(DWORD n)  // node destroyed
{
  for (size_t i = 0; i < g_pend_list.size(); i++)
    if (g_pend_list[i] == n) {
      g_pend_list[i] = g_pend_list.back();
      g_pend_list.pop_back();
      break;
    }
}
static void StartSample(DWORD node, int hook, DWORD caller);
// After the game's StartAnimA / StartAnimB returned.
static void __cdecl StartPost(DWORD node, int i, DWORD caller) {
  g_chg_calls[i]++;
  g_chg_called[i] = 1;
  g_chg_caller[i] = caller;
  bool dirty;
  if (!g_rel_valid || !node)
    dirty = true;
  else if (RelLookup(node) & 1) {
    dirty = false;
    g_start_cached++;
  }  // already cached
  else if (!IsActive(node)) {
    dirty = false;
    g_start_stopped++;
  }  // stopped again at once: no work
  else {
    dirty = true;
    g_start_new++;
    PendAdd(node);  // v1.7.5: every new active start (pruned at rebuild if in
                    // the tree)
    StartSample(node, i, caller);
  }
  if (dirty) {
    g_chg_relevant[i]++;
    g_chg_dirty[i] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
  } else
    g_chg_irrelevant[i]++;
}
// 0x48F1E0: ESI = node, ECX / EDX inputs, 3 stack arguments, callee pops (ret
// 0Ch), returns AL.
// clang-format off
__declspec(naked) static void Hook_StartA(void)
{
    __asm {
        push esi                            ; keep the node
        push dword ptr [esp + 16]           ; argument 3
        push dword ptr [esp + 16]           ; argument 2
        push dword ptr [esp + 16]           ; argument 1
        call dword ptr [g_chg_tramp + 0]     ; the game's StartAnimA (pops its 3 arguments)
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
// clang-format on
// 0x48F3E0: ESI = node, EAX / EDI inputs, no stack arguments, returns AL.
// clang-format off
__declspec(naked) static void Hook_StartB(void)
{
    __asm {
        push esi
        call dword ptr [g_chg_tramp + 4]     ; the game's StartAnimB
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
// clang-format on

// v1.10: nodes created since the last walk (recorded at the creation functions'
// success return)
constexpr int kNewMax = 4096;
static DWORD g_new_nodes[kNewMax];
static volatile LONG g_new_n;
static volatile LONG g_new_overflow;
static int g_partial_create = 1;  // 0 off, 1 shadow, 2 on
static DWORD g_new_win, g_new_active_win, g_create_only_win, g_shadow_ok_win,
    g_shadow_bad_win, g_shadow_fb_win;  // per window
static ULONGLONG g_tot_new, g_tot_new_active, g_tot_create_only,
    g_tot_shadow_ok, g_tot_shadow_bad, g_tot_shadow_fb;
static int g_shadow_details;
constexpr unsigned kShadowBit = 0x40000000u;
// Remembers a node created since the last walk (called at the creation
// functions' success returns). The next walk decides whether it matters
// (AnyNewActive).
static void __cdecl NewNodeRecord(DWORD n) {
  LONG k = InterlockedIncrement(&g_new_n) - 1;
  if (k < kNewMax)
    g_new_nodes[k] = n;
  else
    g_new_overflow = 1;
}
static void NewNodeForget(DWORD n)  // destroyed before the walk looked at it
{
  LONG c = g_new_n < kNewMax ? g_new_n : kNewMax;
  for (LONG k = 0; k < c; k++)
    if (g_new_nodes[k] == n) g_new_nodes[k] = 0;
}
static bool AnyNewActive(
    LONG c)  // SEH: unreadable counts as active (full frame)
{
  __try {
    for (LONG k = 0; k < c; k++) {
      DWORD n = g_new_nodes[k];
      if (n && IsActive(n)) return true;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return true;
  }
  return false;
}
static DWORD g_new_back_a = 0x004876E3, g_new_back_b = 0x00488F1A,
             g_new_back_x = 0x00489661;
static const DWORD kNewSites[3] = {0x004876DE, 0x00488F15, 0x0048965C};
static const BYTE kNewSigs[3][5] = {{0x8B, 0xC3, 0x5F, 0x5E, 0x5D},
                                    {0x8B, 0xC7, 0x5F, 0x5E, 0x59},
                                    {0x8B, 0xC7, 0x5F, 0x5E, 0x5B}};
static bool g_new_ok;
// HOOK CONTRACT  NodeCreateA success return 0x4876DE, entered by a jmp. In: EBX
// = new node.
//   Records the node (registers kept by pushad / popad), then re-executes the
//   displaced "mov eax,ebx / pop edi / pop esi / pop ebp" and continues at
//   0x4876E3. Signature: kNewSigs[0].
// clang-format off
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
        jmp  dword ptr [g_new_back_a]
    }
}
// clang-format on
// HOOK CONTRACT  NodeCreateB success return 0x488F15. In: EDI = new node.
// Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ecx", continues at 0x488F1A.
//   Signature: kNewSigs[1].
// clang-format off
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
        jmp  dword ptr [g_new_back_b]
    }
}
// clang-format on
// HOOK CONTRACT  NodeCreateExt success return 0x48965C. In: EDI = new node.
// Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ebx", continues at 0x489661.
//   Signature: kNewSigs[2].
// clang-format off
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
        jmp  dword ptr [g_new_back_x]
    }
}
// clang-format on
static void* const kNewStubs[3] = {(void*)&Hook_NewA, (void*)&Hook_NewB,
                                   (void*)&Hook_NewX};

// Common handler of the change hooks: finds the node the game function works on
// (from the saved registers / first argument, per kChgHooks table), applies
// that hook's rule and marks the cache dirty only if the change can affect the
// cached list. The game's code then runs unchanged.
static void __cdecl ChgCheck(int i, DWORD* r) {
  g_chg_calls[i]++;
  g_chg_called[i] = 1;
  g_chg_caller[i] = r[8];
  const ChgHook& h = kChgHooks[i];
  DWORD node = 0;
  switch (h.loc) {
    case kNodeInEsi:
      node = r[1];
      break;
    case kNodeInEax:
      node = r[7];
      break;
    case kNodeInEcx:
      node = r[6];
      break;
    case kNodeInArg1:
      node = r[9];
      break;
  }
  if ((i == 13 || i == 14) && node) {
    PendForget(node);
    NewNodeForget(node);
  }  // v1.7.5 / v1.10: destroyed
  bool dirty;
  if (h.rule == kRuleNever)
    dirty = false;
  else if (h.rule == kRuleCreate)
    dirty =
        g_partial_create == 0 || !g_new_ok;  // v1.10: decided at the next walk
  else if (h.rule == kRuleAlways)
    dirty = true;
  else if (!g_rel_valid || !node)
    dirty = true;  // no cache to protect / unknown node
  else {
    BYTE f = RelLookup(node);
    bool hit;
    if (h.rule == kRuleNotCached)
      hit = !(f & 1);
    else if (h.rule == kRuleRootop) {
      // A root node (parent 0) moving between root lists cannot change any
      // subtree: the cached walk checks the root order itself. DetachFromObj
      // (11) only moves ROOT nodes (to the loose list); for a child node it
      // just clears the owner field.
      hit = PendLookup(node) ||
            (i != 11 && f != 0 && GameDword(node + 0x18) != 0);
    } else
      hit = f != 0 || PendLookup(node);  // v1.7.4: + pending
    if (hit)
      g_chg_relevant[i]++;
    else
      g_chg_irrelevant[i]++;
    dirty = hit;
  }
  if (dirty) {
    g_chg_dirty[i] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
  }
}

// v1.7.3: wrapper for the game's root-list sort 0x47D250 (cdecl, one argument:
// the list). Before: record the relevant nodes of the list in order; after:
// compare.
constexpr int kSortMax = 4096;
static DWORD g_sort_before[kSortMax];
static int g_sort_n;
static bool g_sort_too_long;
static ULONGLONG g_sort_changed, g_sort_same;
// Before the game's root-list sort (0x47D250): records the order of the
// relevant nodes in the list.
static void __cdecl SortPre(DWORD list) {
  g_chg_calls[17]++;
  g_chg_called[17] = 1;
  g_sort_n = 0;
  g_sort_too_long = false;
  if (!g_rel_valid || !list) return;
  for (DWORD x = GameDword(list); x && GameDword(x); x = GameDword(x)) {
    if (RelLookup(x)) {
      if (g_sort_n < kSortMax)
        g_sort_before[g_sort_n++] = x;
      else {
        g_sort_too_long = true;
        break;
      }
    }
  }
}
// After the sort: marks the cache dirty only if the relevant nodes' order
// actually changed.
static void __cdecl SortPost(DWORD list) {
  if (!g_rel_valid || !list) return;
  bool changed = g_sort_too_long;
  int k = 0;
  for (DWORD x = GameDword(list); !changed && x && GameDword(x);
       x = GameDword(x)) {
    if (RelLookup(x)) {
      if (k >= g_sort_n || g_sort_before[k] != x) changed = true;
      k++;
    }
  }
  if (k != g_sort_n) changed = true;
  if (changed) {
    g_sort_changed++;
    g_chg_relevant[17]++;
    g_chg_dirty[17] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
  } else {
    g_sort_same++;
    g_chg_irrelevant[17]++;
  }
}
// clang-format off
__declspec(naked) static void Hook_ListSort(void)
{
    __asm {
        mov  eax, dword ptr [esp + 4]      ; list
        push eax
        call SortPre
        add  esp, 4
        push dword ptr [esp + 4]           ; call the game's sort with the same argument
        call dword ptr [g_chg_tramp + 4*17]
        add  esp, 4
        push dword ptr [esp + 4]
        call SortPost
        add  esp, 4
        ret
    }
}
// clang-format on

static DWORD TakeMask(volatile BYTE* a)  // bit i = flag i set; clears the flags
{
  DWORD m = 0;
  for (int i = 0; i < kNumChg; i++)
    if (a[i]) {
      m |= 1u << i;
      a[i] = 0;
    }
  return m;
}
// Turns a bit mask of change hooks into a readable "NodeDestroy+StartAnimA"
// string for the logs.
static void HookNames(DWORD m, char* buf, size_t n) {
  buf[0] = 0;
  for (int i = 0; i < kNumChg; i++)
    if (m & (1u << i)) {
      if (buf[0]) strncat_s(buf, n, "+", _TRUNCATE);
      strncat_s(buf, n, kChgHooks[i].name, _TRUNCATE);
    }
  if (!buf[0]) strncpy_s(buf, n, "none", _TRUNCATE);
}

// --- census counters (per log window) ---
static int g_project_every = 10, g_max_cache_details = 200, g_cache_details,
           g_stack_every = 50;
static DWORD g_cen_frames, g_cen_hits, g_cen_rebuilds, g_cen_resumes,
    g_cen_uncovered, g_cen_skipped;
static ULONGLONG g_cen_cache_sum, g_cen_actual_sum;
static DWORD g_proj_frames;
static unsigned __int64 g_proj_ticks;
static volatile DWORD g_proj_sink;
static ULONGLONG g_tot_frames, g_tot_hits, g_tot_resumes, g_tot_uncovered,
    g_tot_rebuilds;
static ULONGLONG g_last_hook_dump;

// Read-only pass over the cached list, timed (projected cost of a cached walk's
// traversal).
static void ProjectPass(void) {
  size_t n = g_cache.size();
  if (!n) return;
  const DWORD* c = &g_cache[0];
  DWORD sink = 0;
  unsigned __int64 t0 = __rdtsc();
  for (size_t i = 0; i < n; i++) {
    if (g_has_sse && i + 8 < n) {  // prefetch is an SSE instruction
      DWORD p = c[i + 8];
      _mm_prefetch((const char*)(p + 0x1F4), _MM_HINT_T0);
      _mm_prefetch((const char*)(p + 0x258), _MM_HINT_T0);
    }
    DWORD nd = c[i];
    sink += GameDword(nd + 0x258) ^ GameDword(nd + 0x1F4);
  }
  g_proj_ticks += __rdtsc() - t0;
  g_proj_frames++;
  g_proj_sink += sink;
}

// The first `limit` nodes that did work must appear in the cache in the same
// order. Pointer comparison only.
static size_t CoveredUpTo(size_t limit) {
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
// v1.7.2: writer trace with CPU data breakpoints (debug registers), game thread
// only.
// ===========================================================================
static int g_writer_trace = 1;  // ini WriterTrace
static DWORD g_main_tid;        // game thread (set on the first driver call)
static HANDLE g_main_thread, g_dbg_event, g_dbg_done;
static volatile DWORD
    g_dbg_addr[4];  // addresses to watch (4 bytes each), 0 = unused
static volatile LONG g_dbg_armed, g_dbg_arms;  // currently armed / times armed
static ULONGLONG g_dbg_armed_at;
static PVOID g_veh;
struct WriteHit {
  DWORD eip, esp0, esp1, esp2, ebp_ret, which, frame, in_walk;
};
constexpr int kMaxHits = 256;
static WriteHit g_hits[kMaxHits];
static volatile LONG g_hit_count, g_hit_logged;
static volatile LONG g_hit_total;

// Vectored exception handler for the writer trace: on a data-breakpoint hit
// (single step, game thread, armed) records the writing instruction and a few
// return addresses.
static LONG CALLBACK WriterVeh(PEXCEPTION_POINTERS ep) {
  if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP)
    return EXCEPTION_CONTINUE_SEARCH;
  if (GetCurrentThreadId() != g_main_tid) return EXCEPTION_CONTINUE_SEARCH;
  CONTEXT* c = ep->ContextRecord;
  DWORD which = c->Dr6 & 0xF;
  if (!which || !g_dbg_armed) return EXCEPTION_CONTINUE_SEARCH;
  InterlockedIncrement(&g_hit_total);
  LONG k = g_hit_count;
  if (k < kMaxHits) {
    WriteHit& h = g_hits[k];
    h.eip = (DWORD)ep->ExceptionRecord
                ->ExceptionAddress;  // instruction after the write
    h.which = which;
    h.frame = g_frame_no;
    h.in_walk = (DWORD)g_in_walk;
    h.esp0 = h.esp1 = h.esp2 = h.ebp_ret = 0;
    __try {
      const DWORD* sp = (const DWORD*)c->Esp;
      h.esp0 = sp[0];
      h.esp1 = sp[1];
      h.esp2 = sp[2];
      if (c->Ebp) h.ebp_ret = ((const DWORD*)c->Ebp)[1];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_hit_count = k + 1;
  }
  c->Dr6 = 0;
  return EXCEPTION_CONTINUE_EXECUTION;
}

// Helper thread: sets / clears the game thread's debug registers (a thread
// cannot safely change its own debug registers with SetThreadContext).
static DWORD WINAPI DbgThread(LPVOID) {
  for (;;) {
    WaitForSingleObject(g_dbg_event, INFINITE);
    if (!g_main_thread) continue;
    if (SuspendThread(g_main_thread) == (DWORD)-1) continue;
    CONTEXT c;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (GetThreadContext(g_main_thread, &c)) {
      c.Dr0 = g_dbg_addr[0];
      c.Dr1 = g_dbg_addr[1];
      c.Dr2 = g_dbg_addr[2];
      c.Dr3 = g_dbg_addr[3];
      DWORD dr7 = 0;
      for (int i = 0; i < 4; i++)
        if (g_dbg_addr[i])
          dr7 |= (1u << (i * 2)) | (1u << (16 + i * 4)) |
                 (3u << (18 + i * 4));  // local enable, write, 4 bytes
      c.Dr7 = dr7;
      c.Dr6 = 0;
      SetThreadContext(g_main_thread, &c);
    }
    ResumeThread(g_main_thread);
  }
}

static void ArmWatch(DWORD a0, DWORD a1, DWORD a2, DWORD a3)  // all 0 = disarm
{
  if (!g_dbg_event) return;
  g_dbg_addr[0] = a0;
  g_dbg_addr[1] = a1;
  g_dbg_addr[2] = a2;
  g_dbg_addr[3] = a3;
  g_dbg_armed = (a0 | a1 | a2 | a3) ? 1 : 0;
  SetEvent(g_dbg_event);
}

// The sibling subtrees that swapped: walk up from A and B (parent pointers,
// verified in 1.7.1) to their first common ancestor; the two nodes just below
// it are the siblings.
static void WatchSwap(DWORD a, DWORD b) {
  if (!g_writer_trace || g_dbg_armed || g_dbg_arms >= 10 || !a || !b) return;
  DWORD ca[64], cb[64];
  int na = 0, nb = 0;
  for (DWORD x = a; x && na < 64; x = GameDword(x + 0x18)) ca[na++] = x;
  for (DWORD x = b; x && nb < 64; x = GameDword(x + 0x18)) cb[nb++] = x;
  int i = na - 1, j = nb - 1;  // compare from the roots down
  while (i >= 0 && j >= 0 && ca[i] == cb[j]) {
    i--;
    j--;
  }
  if (i < 0 || j < 0) return;  // one is an ancestor of the other
  DWORD sa = ca[i], sb = cb[j];
  ArmWatch(sa, sa + 4, sb, sb + 4);  // next and prev links of both
  g_dbg_arms++;
  g_dbg_armed_at = GetTickCount64();
  Log(g_cache_log,
      "WATCH armed (#%ld) frame %lu: sibling subtrees %08lX (from %08lX) and "
      "%08lX (from %08lX), common parent %08lX; watching next/prev of both\n",
      g_dbg_arms, g_frame_no, sa, a, sb, b, (i + 1 < na) ? ca[i + 1] : 0);
}

static void FlushHits(ULONGLONG now)  // main thread, outside the handler
{
  LONG n = g_hit_count;
  while (g_hit_logged < n) {
    const WriteHit& h = g_hits[g_hit_logged++];
    Log(g_cache_log,
        "WRITE-HIT frame %lu: after-eip %08lX watch %lu in-walk %lu  stack "
        "%08lX %08lX %08lX  [ebp+4] %08lX\n",
        h.frame, h.eip, h.which, h.in_walk, h.esp0, h.esp1, h.esp2, h.ebp_ret);
  }
  if (g_dbg_armed &&
      (now - g_dbg_armed_at > 120000 ||
       g_hit_total > 200)) {  // keep each watch 2 min or 200 hits
    ArmWatch(0, 0, 0, 0);
    Log(g_cache_log, "WATCH disarmed (total hits so far %ld)\n", g_hit_total);
  }
}

// v1.7: what a CACHED build would have done this frame, and whether it would
// have been right.
static void FollowStartSamples(void)  // v1.7.3: right after the walk
{
  for (int k = 0; k < g_ss_n && g_ss_logged < 60; k++, g_ss_logged++) {
    const StartSampleRec& s = g_ss[k];
    bool active = false;
    for (size_t j = 0; j < g_actual.size(); j++)
      if (g_actual[j] == s.node) {
        active = true;
        break;
      }
    Log(g_cache_log,
        "START-NOT-CACHED frame %lu %s node %08lX caller %08lX: in last tree "
        "%s; after next walk: did work %s, link %08lX flags %08lX parent %08lX "
        "owner %08lX\n",
        s.frame, kChgHooks[s.hook].name, s.node, s.caller,
        s.in_tree ? "yes" : "no", active ? "yes" : "no",
        GameDword(s.node + 0x258), GameDword(s.node + 0x1F4),
        GameDword(s.node + 0x18), GameDword(s.node + 0x1C));
  }
  g_ss_n = 0;
}

// ===========================================================================
// v1.8: sampling profiler (helper thread). While the game thread is suspended
// the sampler only reads its registers and stack words; counting happens after
// it has been resumed.
// ===========================================================================
static int g_profile = 1;
static int g_prof_top =
    5000;  // v1.11.2: addresses written per table and window
static int g_prof_every =
    30;  // v1.11.1: seconds per profile window (then reset)
static FILE* g_prof_log;
static void LogModules(FILE* f);
constexpr int kProfBits = 16;
constexpr unsigned kProfSize = 1u << kProfBits;
struct ProfTab {
  DWORD key[kProfSize];
  DWORD all[kProfSize];
  DWORD walk[kProfSize];
  DWORD used;
};
static ProfTab g_p_eip, g_p_ret1, g_p_ret2, g_p_xcall;  // v1.13: xcall
static inline bool AfterCall(
    DWORD v)  // v1.13: v follows a call instruction in X3TC.exe
{
  const BYTE* p = (const BYTE*)v;
  return p[-5] == 0xE8 || (p[-6] == 0xFF && p[-5] == 0x15) ||
         (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0) ||
         (p[-3] == 0xFF && (p[-2] & 0xF8) == 0x50 && p[-2] != 0x54) ||
         (p[-6] == 0xFF && (p[-5] & 0xF8) == 0x90 && p[-5] != 0x94);
}
static volatile LONG g_prof_samples, g_prof_walk, g_prof_fails;
// Profiler table insert: counts one sample for address k (all samples, and
// those inside the walk).
static void ProfAdd(ProfTab& t, DWORD k, bool in_walk) {
  if (!k) return;
  DWORD h = ((k >> 2) * 2654435761u) >> (32 - kProfBits);
  for (DWORD probes = 0; probes < kProfSize; probes++) {
    if (t.key[h] == k) {
      t.all[h]++;
      if (in_walk) t.walk[h]++;
      return;
    }
    if (t.key[h] == 0) {
      if (t.used > kProfSize * 3 / 4) return;  // full: drop (rare addresses)
      t.key[h] = k;
      t.all[h] = 1;
      t.walk[h] = in_walk ? 1 : 0;
      t.used++;
      return;
    }
    h = (h + 1) & (kProfSize - 1);
  }
}
// Writes one profiler table, most-sampled addresses first, up to ProfileTop
// entries.
static void ProfDump(const char* name, ProfTab& t, double secs) {
  std::vector<DWORD> idx;
  for (DWORD i = 0; i < kProfSize; i++)
    if (t.key[i]) idx.push_back(i);
  std::sort(idx.begin(), idx.end(), [&t](DWORD a, DWORD b) {
    return t.walk[a] + t.all[a] > t.walk[b] + t.all[b];
  });
  fprintf(g_prof_log, "# %.0f s %s: %u distinct addresses\n", secs, name,
          (unsigned)idx.size());
  for (size_t i = 0; i < idx.size() && i < (size_t)g_prof_top;
       i++)  // v1.11.2: was 600
    fprintf(g_prof_log, "%s,%08lX,%lu,%lu\n", name, t.key[idx[i]],
            t.all[idx[i]], t.walk[idx[i]]);
  fflush(g_prof_log);
}
// Sampling profiler thread (Profile=1): about every 1-2 ms suspends the game
// thread, records EIP and two return addresses (EBP chain, SEH-guarded),
// resumes it, and writes the tables every ProfileEvery seconds. Its shares are
// a guide; timers are the measure.
static DWORD WINAPI ProfThread(LPVOID) {
  timeBeginPeriod(1);
  ULONGLONG last_dump = GetTickCount64();
  for (;;) {
    Sleep(1);
    if (!g_main_thread) continue;
    bool in_walk = g_in_walk != 0;
    DWORD eip = 0, r1 = 0, r2 = 0, xc = 0;
    if (SuspendThread(g_main_thread) == (DWORD)-1) {
      g_prof_fails++;
      continue;
    }
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    if (GetThreadContext(g_main_thread, &c)) {
      eip = c.Eip;
      __try {  // EBP chain: two return addresses
        const DWORD* fp = (const DWORD*)c.Ebp;
        if (fp) {
          r1 = fp[1];
          const DWORD* fp2 = (const DWORD*)fp[0];
          if (fp2) r2 = fp2[1];
        }
      } __except (EXCEPTION_EXECUTE_HANDLER) {
        r1 = r2 = 0;
      }
      if (eip < 0x00401000 || eip >= 0x00532000) {  // v1.13: outside the game:
                                                    // which game call led here
        __try {
          const DWORD* sp = (const DWORD*)c.Esp;
          for (int i = 0; i < 128; i++) {
            DWORD v = sp[i];
            if (v >= 0x00401006 && v < 0x00532000 && AfterCall(v)) {
              xc = v;
              break;
            }
          }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
          xc = 0;
        }
      }
    }
    in_walk = in_walk && g_in_walk != 0;
    ResumeThread(g_main_thread);
    if (!eip) {
      g_prof_fails++;
      continue;
    }
    g_prof_samples++;
    if (in_walk) g_prof_walk++;
    ProfAdd(g_p_eip, eip, in_walk);
    ProfAdd(g_p_ret1, r1, in_walk);
    ProfAdd(g_p_ret2, r2, in_walk);
    if (xc) ProfAdd(g_p_xcall, xc, in_walk);
    ULONGLONG now = GetTickCount64();
    if (now - last_dump >= (ULONGLONG)g_prof_every * 1000 && g_prof_log) {
      double from = last_dump > g_start_tick
                        ? (last_dump - g_start_tick) / 1000.0
                        : 0.0;  // v1.11.1; v1.11.2: no underflow
      last_dump = now;
      double secs = (now - g_start_tick) / 1000.0;
      fprintf(g_prof_log,
              "# window %.1f-%.1f s: samples %ld, in walk %ld, failed %ld, "
              "walk mode %s\n",
              from, secs, g_prof_samples, g_prof_walk, g_prof_fails,
              kModeNames[g_frame_mode]);
      ProfDump("eip", g_p_eip, secs);
      ProfDump("ret1", g_p_ret1, secs);
      ProfDump("ret2", g_p_ret2, secs);
      ProfDump("xcall", g_p_xcall, secs);
      static bool mods_logged;
      if (!mods_logged) {
        mods_logged = true;
        LogModules(g_prof_log);
      }
      memset(&g_p_eip, 0, sizeof(g_p_eip));
      memset(&g_p_ret1, 0, sizeof(g_p_ret1));
      memset(&g_p_ret2, 0, sizeof(g_p_ret2));
      memset(&g_p_xcall, 0, sizeof(g_p_xcall));
      g_prof_samples = g_prof_walk = g_prof_fails = 0;
    }
  }
  return 0;  // not reached (build fix: C4716)
}

// v1.7.5: what the cached walk (per root) would have done this full frame with
// the old cache. Returns the index in g_actual of the first uncovered node, or
// -1 if correct.
static bool
    g_sim_fallback;  // the cached walk would have switched to full walking
static long SimulateCached(void) {
  size_t k = 0;
  g_sim_fallback = false;
  for (size_t q = 0; q < g_frame_roots.size(); q++) {
    const RootRec& L = g_frame_roots[q];
    if (g_resume_idx >= 0 && (DWORD)g_resume_idx <= L.b)
      return -1;                        // already resumed: full from here
    if (!L.rel) {                       // root unknown to the cache
      if (L.e > L.b) return (long)L.b;  // ...but it did work: missed
      continue;
    }
    if (k >= g_croots.size() || g_croots[k].root != L.root) {
      g_sim_fallback = true;
      return -1;
    }  // root order changed
    const RootRec& C = g_croots[k++];
    DWORD lim = (g_resume_idx >= 0 && (DWORD)g_resume_idx < L.e)
                    ? (DWORD)g_resume_idx
                    : L.e;
    DWORD j = C.b;
    for (DWORD i = L.b; i < lim; i++) {
      DWORD a = g_actual[i];
      while (j < C.e && g_cache[j] != a) j++;
      if (j == C.e) return (long)i;
      j++;
    }
    if (lim < L.e) return -1;  // resumed inside this root
  }
  if (k != g_croots.size()) g_sim_fallback = true;  // expected roots not seen
  return -1;
}

// After a full walk in REPLACEMENT (census on): compares what actually did work
// with the current cache and with what a cached walk would have done; counts
// covered / uncovered frames, logs details, rebuilds the cache from this walk,
// and arms the writer trace on a problem.
static void CensusCheck(DWORD dirty_mask, DWORD called_mask, bool safety) {
  FollowStartSamples();
  g_cen_frames++;
  g_tot_frames++;
  g_cen_actual_sum += g_actual.size();
  if (g_frame_fallback) {
    InvalidateCache();
    g_cen_skipped++;
    return;
  }
  if (!g_cache_valid || dirty_mask) {  // full walk frame: rebuild from it
    if (dirty_mask == kShadowBit &&
        g_cache_valid) {  // v1.10: creations were the only reason: would the
                          // cache have been right?
      long si = SimulateCached();
      if (si < 0 && !g_sim_fallback) {
        g_shadow_ok_win++;
        g_tot_shadow_ok++;
      } else if (si < 0) {
        g_shadow_fb_win++;
        g_tot_shadow_fb++;
      } else {
        g_shadow_bad_win++;
        g_tot_shadow_bad++;
        if (g_shadow_details < 50) {
          g_shadow_details++;
          DWORD nd = g_actual[si];
          Log(g_cache_log,
              "SHADOW-MISS frame %lu: creation-only frame, did-work #%ld of %u "
              "not in cache: node %08lX link %08lX flags %08lX parent %08lX\n",
              g_frame_no, si, (unsigned)g_actual.size(), nd,
              GameDword(nd + 0x258), GameDword(nd + 0x1F4),
              GameDword(nd + 0x18));
        }
      }
    }
    for (int k = 0; k < kNumChg; k++)
      if (dirty_mask & (1u << k)) g_chg_dirty_frames[k]++;
    g_cen_rebuilds++;
    g_tot_rebuilds++;
    RebuildCache();
    g_cen_cache_sum += g_cache.size();
    return;
  }
  g_cen_cache_sum += g_cache.size();
  if (safety) {
    g_safety_checks++;
    g_tot_safety++;
  }
  long i = SimulateCached();
  if (i < 0) {
    if (g_resume_idx >= 0) {
      g_cen_resumes++;
      g_tot_resumes++;
    } else if (g_sim_fallback) {
      g_cf_root_fallbacks++;
      g_tot_cf_fallbacks++;
    } else {
      g_cen_hits++;
      g_tot_hits++;
    }
    if (g_sim_fallback)
      g_force_dirty = 1;  // as CACHED would: rebuild on the next frame
    if (safety)
      RebuildCache();  // safety frame: refresh the cache from this full walk
    return;
  }
  // UNCOVERED: the rules said "no change", but a node that did work would have
  // been missed.
  g_cen_uncovered++;
  g_tot_uncovered++;
  if (safety) {
    g_safety_fails++;
    g_tot_safety_fails++;
    g_cache_broken = true;
    Log(g_cache_log,
        "CACHE OFF frame %lu: safety check found a node the cache would have "
        "missed\n",
        g_frame_no);
    Announce("Cache off. Safety check failed.", kModeReplacement);
  }
  if (g_cache_details < g_max_cache_details) {
    g_cache_details++;
    size_t n = g_cache.size();
    DWORD nd = g_actual[i];
    long pos = -1;
    for (size_t k = 0; k < n; k++)
      if (g_cache[k] == nd) {
        pos = (long)k;
        break;
      }
    char names[400];
    HookNames(called_mask, names, sizeof(names));
    Log(g_cache_log,
        "UNCOVERED frame %lu%s: did-work #%ld of %u not covered by cache (%u): "
        "node %08lX link %08lX flags %08lX parent %08lX owner %08lX, in cache "
        "at %ld (%s); hooks called since last walk: %s\n",
        g_frame_no, safety ? " (safety check)" : "", i,
        (unsigned)g_actual.size(), (unsigned)n, nd, GameDword(nd + 0x258),
        GameDword(nd + 0x1F4), GameDword(nd + 0x18), GameDword(nd + 0x1C), pos,
        pos < 0 ? "missing" : "out of order", names);
    for (long k = i - 3; k <= i + 3; k++)
      if (k >= 0 && k < (long)g_actual.size())
        Log(g_cache_log, "   actual[%ld] %08lX parent %08lX owner %08lX\n", k,
            g_actual[k], GameDword(g_actual[k] + 0x18),
            GameDword(g_actual[k] + 0x1C));
  }
  if (i > 0) WatchSwap(g_actual[i], g_actual[i - 1]);
  RebuildCache();
}

// Writes the session totals of the cache, change hooks and walk features to the
// cache log.
static void DumpHooks(double secs) {
  if (!g_chg_ok) return;
  Log(g_cache_log,
      "# %.0f s: census frames %I64u, cache usable %I64u, resumed %I64u, "
      "rebuilt %I64u, UNCOVERED %I64u, "
      "stack checks %I64u, STACK MISMATCHES %I64u, PARENT MISMATCHES %I64u, "
      "relevant-set overflows %lu (pending %u)\n",
      secs, g_tot_frames, g_tot_hits, g_tot_resumes, g_tot_rebuilds,
      g_tot_uncovered, g_tot_stack_checks, g_tot_stack_mismatches,
      g_tot_parent_mismatches, g_rel_overflows, (unsigned)g_pend_list.size());
  Log(g_cache_log,
      "#   CACHED: frames %I64u, root-order fallbacks %I64u, resumes %I64u, "
      "safety checks %I64u, SAFETY FAILURES %I64u%s\n",
      g_tot_cf, g_tot_cf_fallbacks, g_tot_cf_resumes, g_tot_safety,
      g_tot_safety_fails, g_cache_broken ? " (CACHE OFF)" : "");
  Log(g_cache_log,
      "#   root check (v1.8.1): expected root %I64u, filter says idle %I64u, "
      "filter hit %I64u (false hits %I64u)\n",
      g_tot_root_direct, g_tot_filt_skip, g_tot_filt_pass, g_tot_filt_false);
  Log(g_cache_log,
      "#   key search (v1.9): calls %I64u, hint used %I64u, searched %I64u, "
      "compare checks %I64u, KEY MISMATCHES %I64u\n",
      g_tot_ks_calls, g_tot_ks_hit, g_tot_ks_miss, g_tot_ks_cmp,
      g_tot_ks_cmp_bad);
  Log(g_cache_log,
      "#   ms event loop (v1.9.4): increments %I64u, milliseconds skipped "
      "%I64u\n",
      g_tot_ms_steps, g_tot_ms_skipped);
  Log(g_cache_log,
      "#   new nodes (v1.10): %I64u; frames with an active new node %I64u, "
      "creation-only frames %I64u; shadow ok %I64u, SHADOW BAD %I64u, shadow "
      "fallback %I64u\n",
      g_tot_new, g_tot_new_active, g_tot_create_only, g_tot_shadow_ok,
      g_tot_shadow_bad, g_tot_shadow_fb);
  Log(g_cache_log,
      "#   ListSort: relevant order changed %I64u, unchanged %I64u; StartAnim: "
      "new active %I64u (in tree %I64u, not in tree %I64u), "
      "already cached %I64u, stopped at once %I64u; pending set %lu%s\n",
      g_sort_changed, g_sort_same, g_start_new, g_start_in_tree,
      g_start_off_tree, g_start_cached, g_start_stopped, g_pend.count,
      g_pend_all ? " (overflow: all attach/detach dirty)"
                 : "");  // v1.7.3/v1.7.4
  Log(g_cache_log,
      "#   hook            address        calls  during walk  dirty frames    "
      "relevant  not relevant  last caller  rule\n");
  for (int i = 0; i < kNumChg; i++)
    Log(g_cache_log,
        "#   %-15s %08lX  %10lu  %11I64u  %12I64u  %10I64u  %12I64u     %08lX  "
        "%s\n",
        kChgHooks[i].name, kChgHooks[i].addr, g_chg_calls[i],
        g_chg_during_walk[i], g_chg_dirty_frames[i], g_chg_relevant[i],
        g_chg_irrelevant[i], g_chg_caller[i], kRuleNames[kChgHooks[i].rule]);
}

// v1.9.2: engine's live scene-node count (registry [[0x60464C]+0xC], count at
// +0xC); -1 if unreadable
static long LiveNodeCount(void) {
  long r = -1;
  __try {
    DWORD mgr = *(volatile DWORD*)0x0060464C;
    if (mgr) {
      DWORD reg = *(volatile DWORD*)(mgr + 0xC);
      if (reg) r = (long)*(volatile DWORD*)(reg + 0xC);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    r = -1;
  }
  return r;
}
// v1.11: frame timing (Present wrapper, frame interval, main-thread / process
// CPU, core class)
constexpr DWORD kAddrPresent = 0x004DA500;
static const BYTE kSigPresent[10] = {
    0xA1, 0x34, 0x4C, 0x60, 0x00,
    0x8B, 0x48, 0x18, 0x8B, 0x01};  // mov eax,[604C34] / mov ecx,[eax+18] / mov
                                    // eax,[ecx]
typedef void(__cdecl* PresentFn)(void);
static int g_frame_timing = 1;  // ini FrameTiming
static bool g_pres_ok;          // hook installed
static DWORD g_tramp_present;
static DWORD g_pres_win, g_pres_other,
    g_ecore_win;  // Presents this window (main thread), from other threads, on
                  // a lower-class core
static double g_pres_ms_sum, g_pres_ms_max, g_frame_ms_sum, g_frame_ms_max;
static DWORD g_frame_intervals;
static LONGLONG g_last_present_qpc;
static LARGE_INTEGER g_win_qpc;  // window start (QPC)
static ULONG64 g_win_cycles;     // main-thread cycles at window start
static ULONGLONG g_win_thread100ns, g_win_proc100ns;
static bool g_cpu_base;  // window baselines taken
static BYTE
    g_cpu_class[64];  // efficiency class per logical processor (group 0)
static BYTE g_cpu_class_max;
static bool g_hybrid;
static ULONGLONG g_tot_presents, g_tot_ecore;

static ULONGLONG FtTo100ns(const FILETIME& f) {
  return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime;
}
static void CpuNow(ULONG64* cyc, ULONGLONG* thr,
                   ULONGLONG* proc)  // main thread only
{
  FILETIME c, e, k, u;
  *cyc = 0;
  QueryThreadCycleTime(GetCurrentThread(), cyc);
  *thr = GetThreadTimes(GetCurrentThread(), &c, &e, &k, &u)
             ? FtTo100ns(k) + FtTo100ns(u)
             : 0;
  *proc = GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)
              ? FtTo100ns(k) + FtTo100ns(u)
              : 0;
}

// v1.13: collision pass measurement (0x45DC90) and D3DX import counts
constexpr DWORD kAddrCollide = 0x0045DC90;
constexpr DWORD kSiteCollideCall = 0x0043AF6F;
constexpr DWORD kAddrPairNext = 0x0045E9D0;
static const BYTE kSigCollide[12] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0,
                                     0x83, 0xEC, 0x74, 0x8B, 0x55, 0x08};
static const BYTE kSigPairnext[13] = {0x8B, 0x74, 0x24, 0x3C, 0x83, 0x3E, 0x00,
                                      0x89, 0x74, 0x24, 0x14, 0x0F, 0x85};
static int g_collide_measure = 1, g_d3dx_count = 1;
static bool g_col_ok;
static DWORD g_back_pair = 0x0045E9D7;
static DWORD g_col_pairs;  // game thread only
static DWORD g_col_calls_win, g_col_pairs_win, g_col_obj_samples, g_col_obj_sum,
    g_col_obj_max, g_col_call_no;
static double g_col_ms_sum, g_col_ms_max;
static DWORD g_col_class_max[32];  // per 10 s (collide log)
static ULONGLONG g_col_last_log;
static FILE* g_col_log;
typedef void(__stdcall* CollideFn)(DWORD);
// Counts the objects in the collision pass's 32 lists (and keeps each list's
// maximum for the 10 s collide log). SEH-guarded; returns 0 if a list cannot be
// read.
static DWORD CountColObjects(DWORD obj) {
  DWORD total = 0;
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000) {
        k++;
        n = GameDword(n);
      }
      total += k;
      if (k > g_col_class_max[c]) g_col_class_max[c] = k;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
  return total;
}
// v1.14: shadow pair filter
constexpr DWORD kAddrPairStart = 0x0045DE54;
constexpr DWORD kAddrGenPass = 0x0045D250;
static const BYTE kSigPairstart[11] = {0xF7, 0x46, 0x40, 0x04, 0x04, 0x20,
                                       0x08, 0x8B, 0x56, 0x04, 0x8B};
static const BYTE kSigGenpass[7] = {0x55, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10};
static DWORD g_back_pair_start = 0x0045DE5B, g_back_gen_pass = 0x0045D257;
static int g_col_shadow_every = 8;
static BYTE g_col_shadow_on, g_cur_pred_reject;
static DWORD g_col_model_unsafe_win,
    g_col_gen_pass_win;  // touched from the asm stubs
static DWORD g_sp_pairs_win, g_sp_geo_win, g_sp_flag_win, g_sp_no_pred_win,
    g_sp_stale_unsafe_win, g_sp_stale_diff_win, g_sp_unknown_win,
    g_sp_calls_win;
static double g_sp_ms_sum;
static ULONGLONG g_tot_model_unsafe, g_tot_stale_unsafe;
struct ColSnap {
  DWORD obj;
  int x, y, z, r;
  WORD type, sub;
  DWORD f40, f44;
};
constexpr int kColSnapBits = 14;
constexpr unsigned kColSnapSize = 1u << kColSnapBits;
static ColSnap g_snap[kColSnapSize],
    g_snap1[kColSnapSize];  // v1.14.1: g_snap1 = copy with the refresh rule
static DWORD g_snap_gen[kColSnapSize], g_snap_gen1[kColSnapSize],
    g_snap_cur_gen;
static DWORD g_touch_gen[kColSnapSize],
    g_touch_key[kColSnapSize];  // v1.14.1: objects in a non-reject pair this
                                // pass
static DWORD g_last_a, g_last_b;
static bool g_last_refresh;
static DWORD g_sp_unsafe1_win, g_sp_details;
static ULONGLONG g_tot_unsafe1;
static inline DWORD SnapHash(DWORD o) {
  return ((o >> 3) * 2654435761u) >> (32 - kColSnapBits);
}
// Snapshot table lookup by object address (generation-tagged open addressing).
static const ColSnap* SnapFindIn(const ColSnap* tab, const DWORD* gen,
                                 DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (gen[h] != g_snap_cur_gen) return NULL;
    if (tab[h].obj == o) return &tab[h];
    h = (h + 1) & (kColSnapSize - 1);
  }
  return NULL;
}
static const ColSnap* SnapFind(DWORD o) {
  return SnapFindIn(g_snap, g_snap_gen, o);
}
// Snapshot table insert / overwrite for one object's values.
static void SnapPutIn(ColSnap* tab, DWORD* gen, const ColSnap& v) {
  DWORD h = SnapHash(v.obj);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (gen[h] != g_snap_cur_gen) {
      gen[h] = g_snap_cur_gen;
      tab[h] = v;
      return;
    }
    if (tab[h].obj == v.obj) {
      tab[h] = v;
      return;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Marks an object as part of a non-reject pair earlier in this pass
// (stale-report details).
static void TouchMark(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_touch_gen[h] != g_snap_cur_gen) {
      g_touch_gen[h] = g_snap_cur_gen;
      g_touch_key[h] = o;
      return;
    }
    if (g_touch_key[h] == o) return;
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Was the object part of a non-reject pair earlier in this pass?
static bool Touched(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_touch_gen[h] != g_snap_cur_gen) return false;
    if (g_touch_key[h] == o) return true;
    h = (h + 1) & (kColSnapSize - 1);
  }
  return false;
}
static bool ReadObj(DWORD o, ColSnap* s)  // live values (SEH-guarded)
{
  __try {
    s->obj = o;
    s->f40 = GameDword(o + 0x40);
    s->f44 = GameDword(o + 0x44);
    s->type = *(volatile WORD*)(o + 0x48);
    s->sub = *(volatile WORD*)(o + 0x4A);
    s->r = (int)GameDword(o + 0xA4);
    // v1.14.2: positions are read even for flagged objects. 1.14 / 1.14.1 set
    // them to 0, but the game keeps testing an outer object that was destroyed
    // earlier in the same pass (after a handler it only leaves the current
    // class list, 0x45E0E2 -> 0x45E9E1), reading its real position; the zeros
    // made those pairs look "changed" (all 11 1.14.1 stale reports).
    DWORD p = GameDword(o + 0x70);
    s->x = (int)GameDword(p + 0x30);
    s->y = (int)GameDword(p + 0x34);
    s->z = (int)GameDword(p + 0x38);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}
static void SnapPut(const ColSnap& v) {
  SnapPutIn(g_snap, g_snap_gen, v);
  SnapPutIn(g_snap1, g_snap_gen1, v);
}
// Shadow passes: copies flags, type, radius and position of every object in the
// 32 lists at the start of the pass, so predictions from the copy can be
// compared with live values.
static void SnapTake(DWORD obj) {
  g_snap_cur_gen++;
  g_last_refresh = false;
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000 && k < kColSnapSize / 2) {
        ColSnap v;
        if (ReadObj(n, &v)) SnapPut(v);
        k++;
        n = GameDword(n);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
}
// v1.15: compact per-list copy for skipping
struct ColRec {
  ColSnap v;
};
static std::vector<ColSnap> g_arr[32];
static DWORD g_idx_key[kColSnapSize], g_idx_val[kColSnapSize],
    g_idx_gen[kColSnapSize];  // obj -> (list << 24) | index
static int g_col_mode = 2;    // 0 off, 1 shadow, 2 on
static int g_col_ab_secs =
    0;  // v1.15.2: automatic on <-> off period (0 = never)
static int g_col_skip_min =
    500;  // v1.15.3: skip only when the last object count was at least this
static DWORD
    g_col_last_objs;  // v1.15.3: last known number of objects in the 32 lists
static BYTE g_col_skip_on;
static DWORD g_back_loop_end = 0x0045E9E1;
static DWORD g_sk_last_a, g_sk_last_b;
static bool g_sk_refresh;
static DWORD g_sk_calls_win, g_sk_skipped_win, g_sk_handed_win, g_sk_resync_win,
    g_sk_live_win, g_sk_end_win;
static double g_sk_ms_sum;
// Index from object address to its position in the per-pass copy (list << 24 |
// index).
static void IdxPut(DWORD o, DWORD v) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) {
      g_idx_gen[h] = g_snap_cur_gen;
      g_idx_key[h] = o;
      g_idx_val[h] = v;
      return;
    }
    if (g_idx_key[h] == o) {
      g_idx_val[h] = v;
      return;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Returns the copy record of an object, or NULL if the object was not in the
// copy.
static ColSnap* IdxFind(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) return NULL;
    if (g_idx_key[h] == o) {
      DWORD v = g_idx_val[h];
      return &g_arr[v >> 24][v & 0xFFFFFF];
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
  return NULL;
}
struct CRec {
  int x, y, z, r;
  DWORD kind;
};  // v1.17.3: kind bits 0-1: 0 type0, 1 special, 2 type7, 3 generic; bit 7:
    // rejected by flags
static std::vector<CRec> g_cmp[32];
static __forceinline void MakeCRec(const ColSnap& v, CRec* c) {
  c->x = v.x;
  c->y = v.y;
  c->z = v.z;
  c->r = v.r;
  DWORD k = v.type == 0                                          ? 0
            : (v.type == 4 || (v.type == 0x14 && v.sub == 0x5C)) ? 1
            : v.type == 7                                        ? 2
                                                                 : 3;
  // Same flag test as PredictPairI: such an object is rejected by flags
  // whatever its position.
  if ((v.f40 & 0x8200404) || (v.f44 & 0x20000)) k |= 0x80;
  c->kind = k;
}
static void ArrTake(DWORD obj)  // after SnapTake (same generation)
{
  for (int c = 0; c < 32; c++) g_arr[c].clear();
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000 && k < kColSnapSize / 2) {
        ColSnap v;
        if (ReadObj(n, &v)) {
          g_arr[c].push_back(v);
        }
        k++;
        n = GameDword(n);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  for (int c = 0; c < 32; c++) {
    g_cmp[c].resize(g_arr[c].size());
    for (size_t j = 0; j < g_arr[c].size(); j++) {
      IdxPut(g_arr[c][j].obj, ((DWORD)c << 24) | (DWORD)j);
      MakeCRec(g_arr[c][j], &g_cmp[c][j]);
    }
  }
  g_sk_refresh = false;
}
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b);
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Re-reads one object's live values into its copy record (after the game
// handled its pair).
static void SkRefreshObj(DWORD o) {
  DWORD l, j;
  if (IdxFindPos(o, &l, &j) && l < 32) {
    ColSnap v;
    if (ReadObj(o, &v)) {
      g_arr[l][j] = v;
      MakeCRec(v, &g_cmp[l][j]);
    }
  }
}
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) return false;
    if (g_idx_key[h] == o) {
      *list = g_idx_val[h] >> 24;
      *j = g_idx_val[h] & 0xFFFFFF;
      return true;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
  return false;
}
// Returns the first object, from cur on along the live list, whose pair with
// outer the game must look at; or the list's end marker (an object whose next
// pointer is 0).
static DWORD g_sk_hand_list = 0xFFFFFFFF,
             g_sk_hand_idx;  // v1.17.1 last handed position (copy list / index)
static DWORD SkipFromLive(DWORD outer,
                          DWORD cur)  // v1.15.1 live walk (1.17: fallback)
{
  if (g_sk_refresh) {
    SkRefreshObj(g_sk_last_a);
    SkRefreshObj(g_sk_last_b);
    g_sk_refresh = false;
  }
  DWORD result = cur;
  __try {
    ColSnap la;
    const ColSnap* a = IdxFind(outer);
    if (!a) {
      if (!ReadObj(outer, &la)) goto handover;
      a = &la;
      g_sk_live_win++;
    }
    DWORD list = 0xFFFFFFFF, j = 0;
    if (!IdxFindPos(cur, &list, &j)) list = 0xFFFFFFFF;
    const ColSnap* base =
        list < 32 ? (g_arr[list].empty() ? NULL : &g_arr[list][0]) : NULL;
    DWORD size = list < 32 ? (DWORD)g_arr[list].size() : 0;
    const bool pf = g_has_sse != 0;
    if (pf && base)
      for (DWORD k = j + 1; k < j + 8 && k < size; k++)
        _mm_prefetch((const char*)base[k].obj, _MM_HINT_T0);
    DWORD skipped = 0;
    for (DWORD guard = 0; guard < 1000000; guard++) {
      DWORD nxt = GameDword(cur);
      if (nxt == 0) {
        g_sk_end_win++;
        g_sk_skipped_win += skipped;
        result = cur;
        return result;
      }  // end marker
      const ColSnap* bb;
      ColSnap lb;
      if (base && j < size && base[j].obj == cur) {
        bb = &base[j];
        if (pf && j + 8 < size)
          _mm_prefetch((const char*)base[j + 8].obj, _MM_HINT_T0);
      } else {
        DWORD l2, j2;
        if (IdxFindPos(cur, &l2, &j2)) {
          g_sk_resync_win++;
          list = l2;
          j = j2;
          base = g_arr[list].empty() ? NULL : &g_arr[list][0];
          size = (DWORD)g_arr[list].size();
          bb = &base[j];
        } else {
          if (!ReadObj(cur, &lb)) {
            g_sk_skipped_win += skipped;
            result = cur;
            goto handover;
          }
          bb = &lb;
          g_sk_live_win++;
          base = NULL;
          size = 0;
        }
      }
      int pr = PredictPairI(*a, *bb);
      if (pr != 1 && pr != 2) {
        g_sk_skipped_win += skipped;
        result = cur;
        goto handover;
      }
      skipped++;
      cur = nxt;
      j++;
    }
    g_sk_skipped_win += skipped;
    result = cur;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    result = cur;
  }
handover:
  g_sk_handed_win++;
  g_sk_last_a = outer;
  g_sk_last_b = result;
  g_sk_refresh = true;
  g_sk_hand_list = 0xFFFFFFFF;
  return result;
}
// v1.17: trusted-order skipping (v1.17.1: cheaper hand-offs)
static DWORD g_sk_trust_win, g_sk_fallback_win, g_sk_fall_prev_win,
    g_sk_fall_tail_win, g_sk_hash_win;
static DWORD g_sk_tab, g_sk_tail[32];  // list headers' tail-pred at the copy
static DWORD g_sk_head[32];  // v1.17.1: first object of each copied list
static DWORD g_sk_outer_obj, g_sk_outer_list, g_sk_outer_idx;
static ColSnap* g_sk_outer_rec;  // v1.17.1 outer cache
static ColSnap* g_sk_ref_a;
static ColSnap* g_sk_ref_b;  // v1.17.1 records to refresh
static DWORD g_sk_ref_al, g_sk_ref_aj, g_sk_ref_bl,
    g_sk_ref_bj;  // v1.17.3 their positions
static void SkResetPass(void) {
  g_sk_outer_obj = 0;
  g_sk_outer_rec = NULL;
  g_sk_hand_list = 0xFFFFFFFF;
  g_sk_ref_a = g_sk_ref_b = NULL;
  for (int c = 0; c < 32; c++)
    g_sk_head[c] = g_arr[c].empty() ? 0 : g_arr[c][0].obj;
}
static __forceinline void ReadObjRaw(DWORD o,
                                     ColSnap* s)  // no SEH: caller holds one
{
  s->obj = o;
  s->f40 = GameDword(o + 0x40);
  s->f44 = GameDword(o + 0x44);
  s->type = *(volatile WORD*)(o + 0x48);
  s->sub = *(volatile WORD*)(o + 0x4A);
  s->r = (int)GameDword(o + 0xA4);
  DWORD p = GameDword(o + 0x70);
  s->x = (int)GameDword(p + 0x30);
  s->y = (int)GameDword(p + 0x34);
  s->z = (int)GameDword(p + 0x38);
}
// Trusted-order pair skipping (1.17): called at each pair start with the outer
// object and the game's current inner object. Scans the copy's compact records
// from cur and returns the first object whose pair the game must see, or the
// list's end marker. Before trusting the copy it checks that the handed
// object's live prev is the copy's previous object (and, at a list's end, that
// the header's tail is unchanged); otherwise falls back to SkipFromLive.
// Objects of the last handed pair are re-read first, since the game may have
// changed them.
static DWORD __cdecl SkipFrom(DWORD outer, DWORD cur) {
  DWORD result = cur;
  __try {
    if (g_sk_ref_a) {
      ReadObjRaw(g_sk_ref_a->obj, g_sk_ref_a);
      MakeCRec(*g_sk_ref_a, &g_cmp[g_sk_ref_al][g_sk_ref_aj]);
      g_sk_ref_a = NULL;
    }  // refresh the last handed pair
    if (g_sk_ref_b) {
      ReadObjRaw(g_sk_ref_b->obj, g_sk_ref_b);
      MakeCRec(*g_sk_ref_b, &g_cmp[g_sk_ref_bl][g_sk_ref_bj]);
      g_sk_ref_b = NULL;
    }
    if (g_sk_refresh) {
      g_sk_refresh = false;
      SkRefreshObj(g_sk_last_a);
      SkRefreshObj(g_sk_last_b);
    }  // after a live-walk hand-off
    if (!g_sk_tab) {
      g_sk_fallback_win++;
      return SkipFromLive(outer, cur);
    }
    // outer record (cached per outer)
    if (outer != g_sk_outer_obj) {
      g_sk_outer_obj = outer;
      g_sk_outer_rec = NULL;
      DWORD lo, jo;
      if (IdxFindPos(outer, &lo, &jo) && lo < 32) {
        g_sk_outer_list = lo;
        g_sk_outer_idx = jo;
        g_sk_outer_rec = &g_arr[lo][jo];
      } else
        g_sk_hash_win++;
    }
    if (!g_sk_outer_rec) {
      g_sk_fallback_win++;
      g_sk_outer_obj = 0;
      return SkipFromLive(outer, cur);
    }
    const ColSnap* a = g_sk_outer_rec;
    // position of cur in the copy: successor of the last handed object, a list
    // head, the outer's successor, else hash
    DWORD list = 0xFFFFFFFF, j = 0;
    if (g_sk_hand_list < 32 &&
        g_sk_hand_idx + 1 < g_arr[g_sk_hand_list].size() &&
        g_arr[g_sk_hand_list][g_sk_hand_idx + 1].obj == cur) {
      list = g_sk_hand_list;
      j = g_sk_hand_idx + 1;
    } else if (g_sk_outer_idx + 1 < g_arr[g_sk_outer_list].size() &&
               g_arr[g_sk_outer_list][g_sk_outer_idx + 1].obj == cur) {
      list = g_sk_outer_list;
      j = g_sk_outer_idx + 1;
    } else {
      for (DWORD c = 0; c < 32; c++)
        if (g_sk_head[c] == cur) {
          list = c;
          j = 0;
          break;
        }
      if (list >= 32) {
        g_sk_hash_win++;
        if (!IdxFindPos(cur, &list, &j) || list >= 32) {
          g_sk_fallback_win++;
          return SkipFromLive(outer, cur);
        }
      }
    }
    const ColSnap* base = &g_arr[list][0];
    const CRec* cb = &g_cmp[list][0];  // v1.17.3 compact scan
    const DWORD size = (DWORD)g_arr[list].size();
    const int ax_ = a->x, ay_ = a->y, az_ = a->z, ar_ = a->r;
    const DWORD ak = a->type == 0                                            ? 0
                     : (a->type == 4 || (a->type == 0x14 && a->sub == 0x5C)) ? 1
                     : a->type == 7                                          ? 2
                                    : 3;
    for (DWORD k = j; k < size; k++) {
      const CRec& b = cb[k];
      if (b.kind & 0x80) continue;  // rejected by flags
      const int dx = (int)((DWORD)b.x - (DWORD)ax_),
                dy = (int)((DWORD)b.y - (DWORD)ay_),
                dz = (int)((DWORD)b.z - (DWORD)az_);
      if (dx == (int)0x80000000 || dy == (int)0x80000000 ||
          dz == (int)0x80000000)
        goto not_certain;
      {
        const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy,
                  adz = dz < 0 ? -dz : dz;
        const int rsum = (int)((DWORD)ar_ + (DWORD)b.r);
        const DWORD bk = b.kind & 3;
        if (ak == 0 || bk == 0) {
          if (adx > rsum || ady > rsum || adz > rsum) continue;
          goto not_certain;
        }
        if (ak == 1 || bk == 1) goto not_certain;
        if (rsum < 0 || rsum >= (1 << 28)) goto not_certain;
        if (ak == 2 || bk == 2) {
          const int t7 = 3 * rsum + 250000;
          if (adx > t7 || ady > t7 || adz > t7) continue;
          goto not_certain;
        }
        int m = adx > ady ? adx : ady;
        if (adz > m) m = adz;
        if (m < (1 << 30) && m - (m >> 22) - 2 > rsum + (rsum >> 6) + 2)
          continue;
      }
    not_certain:
      if (k != j) {
        if (GameDword(base[k].obj + 4) != base[k - 1].obj) {
          g_sk_fall_prev_win++;
          g_sk_fallback_win++;
          return SkipFromLive(outer, cur);
        }
        g_sk_trust_win += k - j;
        g_sk_skipped_win += k - j;
      }
      g_sk_handed_win++;
      g_sk_hand_list = list;
      g_sk_hand_idx = k;
      g_sk_ref_a = g_sk_outer_rec;
      g_sk_ref_b = &g_arr[list][k];
      g_sk_ref_al = g_sk_outer_list;
      g_sk_ref_aj = g_sk_outer_idx;
      g_sk_ref_bl = list;
      g_sk_ref_bj = k;
      return base[k].obj;
    }
    DWORD hdr = g_sk_tab + list * 0xC,
          end_marker = hdr + 4;  // end of the copy's list
    if (!size || GameDword(hdr + 8) != g_sk_tail[list] ||
        GameDword(base[size - 1].obj) != end_marker) {
      g_sk_fall_tail_win++;
      g_sk_fallback_win++;
      return SkipFromLive(outer, cur);
    }
    g_sk_trust_win += size - j;
    g_sk_skipped_win += size - j;
    g_sk_end_win++;
    return end_marker;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    result = cur;
    g_sk_outer_obj = 0;
    g_sk_ref_a = g_sk_ref_b = NULL;
  }
  g_sk_handed_win++;
  g_sk_last_a = outer;
  g_sk_last_b = result;
  g_sk_refresh = true;
  return result;
}
static __forceinline int Abs32(
    int a, int b, bool* edge)  // the game's |a-b| on 32-bit wrapped values
{
  int d = (int)((DWORD)a - (DWORD)b);
  if (d == (int)0x80000000) {
    *edge = true;
    return d;
  }
  return d < 0 ? -d : d;
}
// 1 = certainly a plain reject (geometry), 2 = rejected by flags, 0 = not
// certain, -1 = no prediction (special types)
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b) {
  // Flags the game checks on the inner object before any geometry: 0x8200404 in
  // +0x40 or 0x20000 in +0x44 means the pair is never tested (the game's own
  // test at 0x45DE54).
  if ((b.f40 & 0x8200404) || (b.f44 & 0x20000)) return 2;
  int rsum = (int)((DWORD)a.r + (DWORD)b.r);
  bool edge = false;
  int ax = Abs32(b.x, a.x, &edge), ay = Abs32(b.y, a.y, &edge),
      az = Abs32(b.z, a.z, &edge);
  if (edge) return 0;
  int m = ax > ay ? ax : ay;
  if (az > m) m = az;
  if (a.type == 0 || b.type == 0)
    return (ax > rsum || ay > rsum || az > rsum) ? 1 : 0;
  if (a.type == 4 || b.type == 4) return -1;
  if ((a.type == 0x14 && a.sub == 0x5C) || (b.type == 0x14 && b.sub == 0x5C))
    return -1;
  if (a.type == 7 || b.type == 7) {
    int t7 = (int)(DWORD)(((__int64)rsum * 0x30000 + 0x8000) >> 16);
    t7 = (int)((DWORD)t7 + 0x3D090);
    return (ax > t7 || ay > t7 || az > t7) ? 1 : 0;
  }
  if (m >= (1 << 30)) return 0;  // keep clear of the float-to-int overflow
  int t = (int)(DWORD)(((__int64)rsum * 0x1028F + 0x8000) >> 16);
  __int64 low =
      (__int64)m - (m >> 22) - 2;  // a safe lower bound for the game's distance
  return low > (__int64)t ? 1 : 0;
}
static int PredictPair(const ColSnap& a, const ColSnap& b) {
  return PredictPairI(a, b);
}
// Writes a detailed line for a shadow disagreement between the copy and live
// values.
static void LogStale(const char* kind, const ColSnap& sa, const ColSnap& sb,
                     const ColSnap& la, const ColSnap& lb, int ps, int pl) {
  if (!g_col_log || g_sp_details >= 120) return;
  g_sp_details++;
  for (int k = 0; k < 2; k++) {
    const ColSnap& s = k ? sb : sa;
    const ColSnap& l = k ? lb : la;
    bool moved = s.x != l.x || s.y != l.y || s.z != l.z,
         other =
             s.r != l.r || s.f40 != l.f40 || s.f44 != l.f44 || s.type != l.type;
    fprintf(g_col_log,
            "%s frame %lu pred copy %d live %d %s obj %08lX type %u sub %u r "
            "%d->%d f40 %08lX->%08lX f44 %08lX->%08lX pos %d,%d,%d -> %d,%d,%d "
            "(d %d,%d,%d)%s%s%s\n",
            kind, g_frame_no, ps, pl, k ? "inner" : "outer", l.obj, l.type,
            l.sub, s.r, l.r, s.f40, l.f40, s.f44, l.f44, s.x, s.y, s.z, l.x,
            l.y, l.z, l.x - s.x, l.y - s.y, l.z - s.z, moved ? " MOVED" : "",
            other ? " CHANGED" : "", Touched(l.obj) ? " touched-earlier" : "");
  }
  fflush(g_col_log);
}
// v1.16: order check (shadow passes; arrays from ArrTake at the pass start)
static DWORD g_oc_outer, g_oc_list, g_oc_next;
static bool g_oc_valid;
static DWORD g_col_tab;  // v1.16.1: list header table of the current pass
static DWORD g_copy_head[32],
    g_copy_tail[32];  // v1.16.1: headers when the copy was taken
static DWORD g_oc_loops_win, g_oc_match_win, g_oc_new_tail_win,
    g_oc_new_mid_win, g_oc_ahead_win, g_oc_behind_win, g_oc_other_win,
    g_oc_start_miss_win;
static DWORD g_oc_details, g_oc_pair_no;
static ULONGLONG g_tot_oc_mismatch;
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Writes one ORDER detail line (order shadow, 1.16): the expected and actual
// position of the inner object, its neighbours and the list header now and at
// copy time. Per-kind line limits.
static void OcLog(const char* kind, DWORD list, DWORD exp_idx, DWORD got_idx,
                  DWORD size, DWORD outer, DWORD inner) {
  static DWORD tail_lines;  // v1.16.2: per-kind limits
  if (!g_col_log) return;
  if (kind[0] == 'N' && kind[4] == 'A') {
    if (tail_lines >= 20) return;
    tail_lines++;
  }  // "NEW-AT-TAIL"
  else {
    if (g_oc_details >= 150) return;
    g_oc_details++;
  }
  DWORD lo = 99, jo = 0;
  if (!IdxFindPos(outer, &lo, &jo)) {
    lo = 99;
    jo = 0;
  }
  DWORD prv = 0, nxt = 0, head = 0, tail = 0;
  __try {
    prv = GameDword(inner + 4);
    nxt = GameDword(inner);
    if (list < 32 && g_col_tab) {
      head = GameDword(g_col_tab + list * 0xC);
      tail = GameDword(g_col_tab + list * 0xC + 8);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  DWORD lp = 99, jp = 0, ln = 99, jn = 0;
  if (!IdxFindPos(prv, &lp, &jp)) {
    lp = 99;
    jp = 0;
  }
  if (!IdxFindPos(nxt, &ln, &jn)) {
    ln = 99;
    jn = 0;
  }
  DWORD end_marker = list < 32 && g_col_tab ? g_col_tab + list * 0xC + 4 : 0;
  fprintf(
      g_col_log,
      "ORDER %s frame %lu pair %lu list %lu expected %lu got %ld size %lu | "
      "outer %08lX (list %lu idx %lu) inner %08lX"
      " | inner.prev %08lX (list %lu idx %lu)%s inner.next %08lX (list %lu idx "
      "%lu)%s"
      " | header now head %08lX tail %08lX, at copy head %08lX tail %08lX\n",
      kind, g_frame_no, g_oc_pair_no, list, exp_idx, (long)got_idx, size, outer,
      lo, jo, inner, prv, lp, jp,
      (list < 32 && prv == g_col_tab + list * 0xC) ? " (=header)" : "", nxt, ln,
      jn, nxt == end_marker ? " (=end)" : "", head, tail,
      list < 32 ? g_copy_head[list] : 0, list < 32 ? g_copy_tail[list] : 0);
  fflush(g_col_log);
}
// Order shadow (1.16): is the game on the object the copy's order predicts?
// Classifies every pair as match, new at tail, new in the middle, skipped
// ahead, backwards or other list. This is the evidence (~3.1 billion checks)
// behind trusting the order in SkipFrom.
static void OrderCheck(DWORD outer, DWORD inner) {
  g_oc_pair_no++;
  DWORD li = 0, ji = 0, lo = 0, jo = 0;
  bool known = IdxFindPos(inner, &li, &ji);
  bool oknown = IdxFindPos(outer, &lo, &jo);
  bool new_loop =
      !g_oc_valid || outer != g_oc_outer || (known && li != g_oc_list);
  DWORD exp_list, exp_idx;
  if (new_loop) {
    g_oc_loops_win++;
    if (!known) {
      g_oc_new_mid_win++;
      g_tot_oc_mismatch++;
      OcLog("LOOP-START-NOT-IN-COPY", 99, 0, 0xFFFFFFFF, 0, outer, inner);
      g_oc_valid = false;
      g_oc_outer = outer;
      return;
    }
    exp_list = li;
    exp_idx = (oknown && lo == li) ? jo + 1 : 0;
    if (ji != exp_idx) {
      g_oc_start_miss_win++;
      g_tot_oc_mismatch++;
      OcLog("LOOP-START", li, exp_idx, ji, (DWORD)g_arr[li].size(), outer,
            inner);
    } else
      g_oc_match_win++;
    g_oc_outer = outer;
    g_oc_list = li;
    g_oc_next = ji + 1;
    g_oc_valid = true;
    return;
  }
  exp_list = g_oc_list;
  exp_idx = g_oc_next;
  DWORD size = exp_list < 32 ? (DWORD)g_arr[exp_list].size() : 0;
  if (!known) {
    if (exp_idx >= size) {
      g_oc_new_tail_win++;
      OcLog("NEW-AT-TAIL", exp_list, exp_idx, 0xFFFFFFFF, size, outer, inner);
    } else {
      g_oc_new_mid_win++;
      OcLog("NEW-IN-MIDDLE", exp_list, exp_idx, 0xFFFFFFFF, size, outer, inner);
    }
    g_tot_oc_mismatch++;
    return;  // expected position unchanged
  }
  if (li != exp_list) {
    g_oc_other_win++;
    g_tot_oc_mismatch++;
    OcLog("OTHER-LIST", exp_list, exp_idx, ji, size, outer, inner);
  } else if (ji == exp_idx)
    g_oc_match_win++;
  else if (ji > exp_idx) {
    g_oc_ahead_win++;
    g_tot_oc_mismatch++;
    OcLog("SKIPPED-COPY-OBJECTS", li, exp_idx, ji, size, outer, inner);
  } else {
    g_oc_behind_win++;
    g_tot_oc_mismatch++;
    OcLog("BACKWARDS", li, exp_idx, ji, size, outer, inner);
  }
  g_oc_outer = outer;
  g_oc_list = li;
  g_oc_next = ji + 1;
  g_oc_valid = true;
}
// Shadow pass, per pair: predicts the pair from live values and from both
// copies (plain and refreshed) and counts any case where a copy says "reject"
// while live values say the game may act (snap_unsafe / refresh unsafe). Also
// runs the order check.
static void __cdecl ColPairShadow(DWORD outer, DWORD inner) {
  if (g_last_refresh) {  // v1.14.1 rule: re-read both objects of the last
                         // non-reject pair
    ColSnap v;
    if (ReadObj(g_last_a, &v)) SnapPutIn(g_snap1, g_snap_gen1, v);
    if (ReadObj(g_last_b, &v)) SnapPutIn(g_snap1, g_snap_gen1, v);
    g_last_refresh = false;
  }
  OrderCheck(outer, inner);
  g_sp_pairs_win++;
  ColSnap la, lb;
  if (!ReadObj(outer, &la) || !ReadObj(inner, &lb)) {
    g_cur_pred_reject = 0;
    g_sp_no_pred_win++;
    return;
  }
  int pl = PredictPair(la, lb);
  g_cur_pred_reject = pl == 1;
  if (pl == 1)
    g_sp_geo_win++;
  else if (pl == 2)
    g_sp_flag_win++;
  else if (pl < 0)
    g_sp_no_pred_win++;
  if (pl == 0 || pl < 0) {
    g_last_a = outer;
    g_last_b = inner;
    g_last_refresh = true;
    TouchMark(outer);
    TouchMark(inner);
  }
  const ColSnap* sa = SnapFind(outer);
  const ColSnap* sb = SnapFind(inner);
  if (!sa || !sb) {
    g_sp_unknown_win++;
    return;
  }
  int ps = PredictPair(*sa, *sb);
  if ((ps == 1 || ps == 2) && pl != 1 && pl != 2) {
    g_sp_stale_unsafe_win++;
    g_tot_stale_unsafe++;
    if (g_sp_details < 40) LogStale("STALE-START", *sa, *sb, la, lb, ps, pl);
  }
  if (ps != pl) g_sp_stale_diff_win++;
  const ColSnap* ta = SnapFindIn(g_snap1, g_snap_gen1, outer);
  const ColSnap* tb = SnapFindIn(g_snap1, g_snap_gen1, inner);
  if (ta && tb) {
    int p1 = PredictPair(*ta, *tb);
    if ((p1 == 1 || p1 == 2) && pl != 1 && pl != 2) {
      g_sp_unsafe1_win++;
      g_tot_unsafe1++;
      LogStale("STALE-REFRESHED", *ta, *tb, la, lb, p1, pl);
    }
  }
}
// HOOK CONTRACT  0x45DE54 (start of each pair in the collision loop), entered
// by a jmp.
//   In: EBX = outer object, ESI = inner object, [esp+14h] = the loop's current
//   inner. Skip pass: SkipFrom picks the next pair the game must see; ESI and
//   [esp+14h] are set to it, or execution continues at the loop end 0x45E9E1 if
//   it is the list's end marker. Shadow pass: ColPairShadow checks the pair
//   (pushad / popad). Plain: nothing. In all cases the displaced "test
//   [esi+40h],0x8200404" is re-executed and the game continues at its own next
//   instruction (g_back_pair_start) with EAX / ECX / EDX preserved.
// clang-format off
__declspec(naked) static void Hook_PairStart(void)   // 0x45DE54: each pair (EBX outer, ESI inner)
{
    __asm {
        cmp  byte ptr [g_col_skip_on], 0
        jne  skip
        cmp  byte ptr [g_col_shadow_on], 0
        je   plain
        pushad
        push esi
        push ebx
        call ColPairShadow
        add  esp, 8
        popad
    plain:
        test dword ptr [esi + 0x40], 0x8200404
        jmp  dword ptr [g_back_pair_start]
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
        jmp  dword ptr [g_back_pair_start]
    endlist:
        jmp  dword ptr [g_back_loop_end]
    }
}
// clang-format on
// HOOK CONTRACT  0x45D250 (generic accept path of the pair test), entered by a
// jmp.
//   Counts calls; in a shadow pass, a call for a pair we predicted as a certain
//   reject counts as model_unsafe. Re-executes the displaced prologue (push ebp
//   / push esi / push edi / mov edi,[esp+10h]) and continues in the game's
//   code.
// clang-format off
__declspec(naked) static void Hook_GenPass(void)     // 0x45D250: generic accept path
{
    __asm {
        inc  dword ptr [g_col_gen_pass_win]
        cmp  byte ptr [g_col_shadow_on], 0
        je   plain
        cmp  byte ptr [g_cur_pred_reject], 0
        je   plain
        inc  dword ptr [g_col_model_unsafe_win]
    plain:
        push ebp
        push esi
        push edi
        mov  edi, dword ptr [esp + 0x10]
        jmp  dword ptr [g_back_gen_pass]
    }
}
// clang-format on

// ---- v1.18.3: shot counter (collision list 0)
// ---------------------------------------------- List 0 of the collision pass
// is empty in calm and fills only while ships fight (1.18.2: peak ~826, ~110 s
// per battle), so it is most likely the shots in flight. Once per collision
// pass (before the game's pass) list 0 is read, its object addresses sorted and
// compared with the previous pass: addresses not seen before = new objects
// (shots fired), addresses gone = shots ended (hit or out of range); time from
// first to last pass seen = lifetime. New objects are also tallied by type
// (+0x48) / subtype (+0x4A) to check that they are shots. Measurement only:
// nothing in the game is changed. X3Perf-shots.log: one line per second while
// list 0 is in use, one summary line per battle (list 0 non-empty until it has
// been empty for 5 s), own cost logged. An address reused within one frame
// (object freed, new one put in the same memory) counts once: a possible small
// undercount, reported as such.
static bool g_shot_on = true;
static FILE* g_shot_log;
static DWORD g_sh_cur[16384],
    g_sh_cur_n;  // this pass: list-0 addresses (sorted)
static DWORD g_sh_prev[16384], g_sh_prev_n;  // previous pass
static double g_sh_birth[16384],
    g_sh_cur_birth[16384];  // ms of first pass seen, aligned with g_sh_prev /
                            // g_sh_cur
static WORD g_sh_type[16384];  // type/subtype read at walk time
static WORD g_sh_sub[16384];
static DWORD g_sh_truncated;
// per second
static DWORD g_sh_new_s, g_sh_gone_s, g_sh_max_s, g_sh_passes_s;
static double g_sh_life_sum_s;
static DWORD g_sh_life_ns;
static double g_sh_life_max_s;
static unsigned __int64 g_sh_ticks_s;
struct ShTypeCount {
  DWORD key, n;
};
static ShTypeCount g_sh_types_s[16];
static DWORD g_sh_types_n;
// per battle
static bool g_sh_in_battle;
static DWORD g_sh_battle_no;
static double g_sh_battle_start, g_sh_last_non_empty;
static unsigned __int64 g_sh_b_new, g_sh_b_gone;
static DWORD g_sh_b_peak;
static double g_sh_b_life_sum;
static DWORD g_sh_b_life_n;
static ULONGLONG g_sh_last_log;

static DWORD ShotWalk(DWORD obj)  // SEH only, no C++ objects
{
  DWORD n = 0;
  __try {
    DWORD hdr = GameDword(obj + 0x50);  // list 0 header: {Head, 0, TailPred}
    DWORD node = GameDword(hdr);
    while (node && GameDword(node) != 0) {  // end marker = header+4 (next == 0)
      if (n >= 16384) {
        g_sh_truncated++;
        break;
      }
      g_sh_cur[n] = node;
      g_sh_type[n] = *(volatile WORD*)(node + 0x48);
      g_sh_sub[n] = *(volatile WORD*)(node + 0x4A);
      n++;
      node = GameDword(node);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    n = 0;
  }
  return n;
}
// Counts one new list-0 object under its type:subtype key (up to 16 kinds per
// second).
static void ShotTypeAdd(WORD t, WORD s) {
  DWORD key = ((DWORD)t << 16) | s;
  for (DWORD i = 0; i < g_sh_types_n; i++)
    if (g_sh_types_s[i].key == key) {
      g_sh_types_s[i].n++;
      return;
    }
  if (g_sh_types_n < 16) {
    g_sh_types_s[g_sh_types_n].key = key;
    g_sh_types_s[g_sh_types_n].n = 1;
    g_sh_types_n++;
  }
}
// Shot counter, once per collision pass: reads list 0, sorts the addresses, and
// merges with the previous pass: new addresses = shots fired, missing ones =
// shots ended (with lifetime). Also tracks battles (list 0 non-empty until
// empty for 5 s). Times itself.
static void ShotPass(DWORD obj, double now_ms) {
  unsigned __int64 t0 = __rdtsc();
  DWORD n = ShotWalk(obj);
  if (n || g_sh_prev_n) {
    // sort addresses together with their type/subtype
    static DWORD idx[16384];
    for (DWORD i = 0; i < n; i++) idx[i] = i;
    std::sort(idx, idx + n,
              [](DWORD a, DWORD b) { return g_sh_cur[a] < g_sh_cur[b]; });
    static DWORD a2[16384];
    static WORD t2[16384], s2[16384];
    for (DWORD i = 0; i < n; i++) {
      a2[i] = g_sh_cur[idx[i]];
      t2[i] = g_sh_type[idx[i]];
      s2[i] = g_sh_sub[idx[i]];
    }
    DWORD i = 0, j = 0;
    while (i < n || j < g_sh_prev_n) {
      if (j >= g_sh_prev_n || (i < n && a2[i] < g_sh_prev[j])) {  // new
        g_sh_cur_birth[i] = now_ms;
        g_sh_new_s++;
        g_sh_b_new++;
        ShotTypeAdd(t2[i], s2[i]);
        i++;
      } else if (i >= n || g_sh_prev[j] < a2[i]) {  // gone
        double life = now_ms - g_sh_birth[j];
        g_sh_gone_s++;
        g_sh_b_gone++;
        g_sh_life_sum_s += life;
        g_sh_life_ns++;
        if (life > g_sh_life_max_s) g_sh_life_max_s = life;
        g_sh_b_life_sum += life;
        g_sh_b_life_n++;
        j++;
      } else {
        g_sh_cur_birth[i] = g_sh_birth[j];
        i++;
        j++;
      }  // still there
    }
    memcpy(g_sh_prev, a2, n * sizeof(DWORD));
    memcpy(g_sh_birth, g_sh_cur_birth, n * sizeof(double));
    g_sh_prev_n = n;
  }
  if (n > g_sh_max_s) g_sh_max_s = n;
  if (n > g_sh_b_peak) g_sh_b_peak = n;
  if (n) {
    if (!g_sh_in_battle) {
      g_sh_in_battle = true;
      g_sh_battle_no++;
      g_sh_battle_start = now_ms;
    }
    g_sh_last_non_empty = now_ms;
  }
  g_sh_passes_s++;
  g_sh_ticks_s += __rdtsc() - t0;
}
static void ShotTick(ULONGLONG now)  // main thread, from FlushWindow
{
  if (!g_shot_log || now - g_sh_last_log < 1000) return;
  double secs = (now - g_sh_last_log) / 1000.0,
         t = (now - g_start_tick) / 1000.0;
  g_sh_last_log = now;
  if (g_sh_max_s || g_sh_new_s || g_sh_gone_s) {
    double cost_ms = g_tsc_per_ms > 0 ? (double)g_sh_ticks_s / g_tsc_per_ms /
                                            (g_sh_passes_s ? g_sh_passes_s : 1)
                                      : 0;
    char types[400];
    size_t L = 0;
    types[0] = 0;
    for (DWORD k = 0; k < g_sh_types_n; k++)
      L += _snprintf_s(types + L, sizeof(types) - L, _TRUNCATE, "%s%lu:%lu=%lu",
                       k ? " " : "", g_sh_types_s[k].key >> 16,
                       g_sh_types_s[k].key & 0xFFFF, g_sh_types_s[k].n);
    fprintf(g_shot_log, "%.1f,%lu,%.1f,%.1f,%.0f,%.0f,%.4f,%s\n", t, g_sh_max_s,
            g_sh_new_s / secs, g_sh_gone_s / secs,
            g_sh_life_ns ? g_sh_life_sum_s / g_sh_life_ns : 0.0,
            g_sh_life_max_s, cost_ms, types);
  }
  if (g_sh_in_battle && g_sh_prev_n == 0 &&
      (double)(now - g_start_tick) - g_sh_last_non_empty >= 5000.0) {
    double dur = (g_sh_last_non_empty - g_sh_battle_start) / 1000.0;
    fprintf(g_shot_log,
            "# battle %lu: %.1f-%.1f s (%.0f s), shots fired %llu, ended %llu, "
            "peak in flight %lu, average lifetime %.0f ms%s\n",
            g_sh_battle_no, g_sh_battle_start / 1000.0,
            g_sh_last_non_empty / 1000.0, dur, g_sh_b_new, g_sh_b_gone,
            g_sh_b_peak, g_sh_b_life_n ? g_sh_b_life_sum / g_sh_b_life_n : 0.0,
            g_sh_truncated ? " (list cut at 16384!)" : "");
    g_sh_in_battle = false;
    g_sh_b_new = g_sh_b_gone = 0;
    g_sh_b_peak = 0;
    g_sh_b_life_sum = 0;
    g_sh_b_life_n = 0;
  }
  fflush(g_shot_log);
  g_sh_new_s = g_sh_gone_s = g_sh_max_s = g_sh_passes_s = 0;
  g_sh_life_sum_s = 0;
  g_sh_life_ns = 0;
  g_sh_life_max_s = 0;
  g_sh_ticks_s = 0;
  g_sh_types_n = 0;
}

// Replaces the call at 0x43AF6F to the collision pass 0x45DC90 (__stdcall, obj
// = the pass's owner; lists at [obj+0x50]). Decides per pass: shadow (every
// 64th in ColMode 2), skip (copy taken, trusted-order skipping during the
// game's loop) or plain; runs the shot counter; then calls the game's pass and
// times it. The game's pass always runs: skipping happens inside it.
static void __stdcall Hook_Collide(DWORD obj) {
  if (g_shot_on) {
    ShotPass(obj, (double)(GetTickCount64() - g_start_tick));
  }
  if ((g_col_call_no % 30) == 0) {  // every 30th call: object counts
    DWORD n = CountColObjects(obj);
    g_col_obj_samples++;
    g_col_obj_sum += n;
    if (n > g_col_obj_max) g_col_obj_max = n;
    g_col_last_objs = n;
  }
  bool shadow = false, skip = false;
  if (g_col_mode == 1)
    shadow = g_col_shadow_every > 0 &&
             (g_col_call_no % (DWORD)g_col_shadow_every) == 1;
  else if (g_col_mode == 2) {
    shadow = (g_col_call_no % 64) == 1;
    skip = !shadow && g_col_last_objs >= (DWORD)g_col_skip_min;
  }
  g_col_call_no++;
  DWORD u0 = g_col_model_unsafe_win;
  if (shadow) {
    SnapTake(obj);
    ArrTake(obj);
    g_oc_valid = false;
    g_oc_pair_no = 0;
    g_col_shadow_on = 1;
    g_cur_pred_reject = 0;
    __try {
      g_col_tab = GameDword(obj + 0x50);
      for (int c = 0; c < 32; c++) {
        g_copy_head[c] = GameDword(g_col_tab + c * 0xC);
        g_copy_tail[c] = GameDword(g_col_tab + c * 0xC + 8);
      }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      g_col_tab = 0;
    }
  }  // v1.16: + arrays for the order check
  if (skip) {
    g_snap_cur_gen++;
    ArrTake(obj);
    g_col_skip_on = 1;
    __try {
      g_sk_tab = GameDword(obj + 0x50);
      for (int c = 0; c < 32; c++)
        g_sk_tail[c] = GameDword(g_sk_tab + c * 0xC + 8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
      g_sk_tab = 0;
    }
    SkResetPass();
    DWORD t = 0;
    for (int c = 0; c < 32; c++) t += (DWORD)g_arr[c].size();
    g_col_last_objs = t;
  }
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  ((CollideFn)kAddrCollide)(obj);
  QueryPerformanceCounter(&t1);
  g_col_shadow_on = 0;
  g_cur_pred_reject = 0;
  g_col_skip_on = 0;
  double ms =
      (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
  if (shadow) {
    g_sp_calls_win++;
    g_sp_ms_sum += ms;
    g_tot_model_unsafe += g_col_model_unsafe_win - u0;
  } else if (skip) {
    g_sk_calls_win++;
    g_sk_ms_sum += ms;
  }  // v1.15 (timing includes the copy)
  else {
    g_col_calls_win++;
    g_col_ms_sum += ms;
    if (ms > g_col_ms_max) g_col_ms_max = ms;
  }
}

struct DxImp {
  char name[48];
  DWORD* slot;
  DWORD orig;
  volatile LONG calls;
  LONG last10;
};
static DxImp g_dx[32];
static int g_dx_n;
static BYTE* g_dx_stubs;
static int PrepareD3DXCounters(
    void)  // builds stubs; slots are written later (threads suspended)
{
  BYTE* exe = (BYTE*)GetModuleHandleA(NULL);
  BYTE* dx = (BYTE*)GetModuleHandleA("d3dx9_37.dll");
  if (!exe || !dx) return 0;
  PIMAGE_NT_HEADERS ntx =
      (PIMAGE_NT_HEADERS)(dx + ((PIMAGE_DOS_HEADER)dx)->e_lfanew);
  DWORD dx_end = (DWORD)dx + ntx->OptionalHeader.SizeOfImage;
  PIMAGE_NT_HEADERS nt =
      (PIMAGE_NT_HEADERS)(exe + ((PIMAGE_DOS_HEADER)exe)->e_lfanew);
  IMAGE_DATA_DIRECTORY dir =
      nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) return 0;
  g_dx_stubs = (BYTE*)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE,
                                   PAGE_EXECUTE_READWRITE);
  if (!g_dx_stubs) return 0;
  for (PIMAGE_IMPORT_DESCRIPTOR d =
           (PIMAGE_IMPORT_DESCRIPTOR)(exe + dir.VirtualAddress);
       d->Name; d++) {
    if (_stricmp((const char*)(exe + d->Name), "d3dx9_37.dll") != 0) continue;
    PIMAGE_THUNK_DATA32 names =
        (PIMAGE_THUNK_DATA32)(exe + d->OriginalFirstThunk);
    DWORD* iat = (DWORD*)(exe + d->FirstThunk);
    for (int i = 0; names[i].u1.AddressOfData && g_dx_n < 32; i++) {
      DWORD cur = iat[i];
      if (cur < (DWORD)dx || cur >= dx_end)
        continue;  // not pointing into d3dx9_37: leave it
      DxImp& m = g_dx[g_dx_n];
      if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32)
        _snprintf_s(m.name, sizeof(m.name), _TRUNCATE, "#%lu",
                    names[i].u1.Ordinal & 0xFFFF);
      else
        strncpy_s(
            m.name, sizeof(m.name),
            (const char*)((PIMAGE_IMPORT_BY_NAME)(exe +
                                                  names[i].u1.AddressOfData))
                ->Name,
            _TRUNCATE);
      m.slot = &iat[i];
      m.orig = cur;
      m.calls = 0;
      BYTE* st = g_dx_stubs + g_dx_n * 16;  // lock inc [calls]; jmp [orig]
      st[0] = 0xF0;
      st[1] = 0xFF;
      st[2] = 0x05;
      *(DWORD*)(st + 3) = (DWORD)&m.calls;
      st[7] = 0xFF;
      st[8] = 0x25;
      *(DWORD*)(st + 9) = (DWORD)&m.orig;
      g_dx_n++;
    }
  }
  FlushInstructionCache(GetCurrentProcess(), g_dx_stubs, 4096);
  return g_dx_n;
}
// Points the game's d3dx9_37 import slots at the counting stubs (threads
// suspended).
static bool PatchD3DXSlots(void) {
  for (int k = 0; k < g_dx_n; k++) {
    DWORD old;
    if (!VirtualProtect(g_dx[k].slot, 4, PAGE_READWRITE, &old)) return false;
    InterlockedExchange((volatile LONG*)g_dx[k].slot,
                        (LONG)(DWORD)(g_dx_stubs + k * 16));
    VirtualProtect(g_dx[k].slot, 4, old, &old);
  }
  return true;
}
static void ColLogTick(ULONGLONG now)  // main thread, from FlushWindow
{
  if (!g_col_log || now - g_col_last_log < 10000) return;
  double secs = (now - g_col_last_log) / 1000.0;
  g_col_last_log = now;
  char line[1200];
  size_t L = 0;
  L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, "%.1f,lists_max",
                   (now - g_start_tick) / 1000.0);
  for (int c = 0; c < 32; c++) {
    L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%lu",
                     g_col_class_max[c]);
    g_col_class_max[c] = 0;
  }
  fprintf(g_col_log, "%s\n", line);
  if (g_dx_n) {
    L = 0;
    L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE,
                     "%.1f,d3dx_calls_per_s", (now - g_start_tick) / 1000.0);
    for (int k = 0; k < g_dx_n; k++) {
      LONG c = InterlockedExchange(&g_dx[k].calls, 0);
      if (c)
        L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%s=%.0f",
                         g_dx[k].name, c / secs);
    }
    fprintf(g_col_log, "%s\n", line);
  }
  fflush(g_col_log);
}

// v1.18: export tables of a few DLLs (to name profile addresses)
static void DumpExports(FILE* f, const char* mod_name) {
  HMODULE h = GetModuleHandleA(mod_name);
  if (!h || !f) {
    if (f) fprintf(f, "# %s: not loaded\n", mod_name);
    return;
  }
  __try {
    BYTE* b = (BYTE*)h;
    PIMAGE_NT_HEADERS nt =
        (PIMAGE_NT_HEADERS)(b + ((PIMAGE_DOS_HEADER)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress) {
      fprintf(f, "# %s: no exports\n", mod_name);
      return;
    }
    PIMAGE_EXPORT_DIRECTORY ed =
        (PIMAGE_EXPORT_DIRECTORY)(b + dir.VirtualAddress);
    DWORD* funcs = (DWORD*)(b + ed->AddressOfFunctions);
    DWORD* names = (DWORD*)(b + ed->AddressOfNames);
    WORD* ords = (WORD*)(b + ed->AddressOfNameOrdinals);
    fprintf(f, "# %s base %08lX size %08lX: %lu functions, %lu names\n",
            mod_name, (DWORD)b, nt->OptionalHeader.SizeOfImage,
            ed->NumberOfFunctions, ed->NumberOfNames);
    for (DWORD i = 0; i < ed->NumberOfNames; i++) {
      DWORD rva = funcs[ords[i]];
      if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size)
        continue;  // forwarder
      fprintf(f, "%s,%08lX,%s\n", mod_name, (DWORD)b + rva,
              (const char*)(b + names[i]));
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    fprintf(f, "# %s: read failed\n", mod_name);
  }
}
static void PathNextToDll(char* out, size_t n, const char* name);
// Writes the export tables of the system DLLs the profile shows
// (X3Perf-exports.log), so sampled addresses can be given names.
static void WriteExportMap(void) {
  char path[MAX_PATH], name[64];
  strncpy_s(name, sizeof(name), "X3Perf-exports.log", _TRUNCATE);
  PathNextToDll(path, sizeof(path), name);
  FILE* f = _fsopen(path, "w", _SH_DENYWR);
  if (!f) return;
  const char* mods[] = {"ntdll.dll",    "kernelbase.dll", "kernel32.dll",
                        "d3dx9_37.dll", "d3d9.dll",       "msvcr80.dll",
                        "msvcr90.dll",  "msvcrt.dll",     "ucrtbase.dll",
                        "user32.dll",   "win32u.dll"};
  for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); i++)
    DumpExports(f, mods[i]);
  fclose(f);
}

// v1.12: loaded modules (to name addresses in the profile)
static void LogModules(FILE* f) {
  if (!f) return;
  HANDLE snap = CreateToolhelp32Snapshot(
      TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
  if (snap == INVALID_HANDLE_VALUE) {
    fprintf(f, "# modules: snapshot failed\n");
    return;
  }
  MODULEENTRY32 me;
  me.dwSize = sizeof(me);
  for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
    fprintf(f, "# module %08lX-%08lX %s\n", (DWORD)me.modBaseAddr,
            (DWORD)me.modBaseAddr + me.modBaseSize, me.szModule);
  CloseHandle(snap);
  fflush(f);
}

// Wraps the game's Present wrapper 0x4DA500 (one caller, 0x4E3817): times
// Present, the interval between frames and which core class (P / E) the game
// thread is on. The game's call is unchanged.
static void __cdecl Hook_Present(void) {
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  ((PresentFn)g_tramp_present)();
  QueryPerformanceCounter(&t1);
  if (GetCurrentThreadId() != g_main_tid) {
    g_pres_other++;
    return;
  }
  double ms =
      (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
  g_pres_win++;
  g_tot_presents++;
  g_pres_ms_sum += ms;
  if (ms > g_pres_ms_max) g_pres_ms_max = ms;
  if (g_last_present_qpc) {
    double f = (double)(t0.QuadPart - g_last_present_qpc) * 1000.0 /
               (double)g_qpf.QuadPart;
    g_frame_intervals++;
    g_frame_ms_sum += f;
    if (f > g_frame_ms_max) g_frame_ms_max = f;
  }
  g_last_present_qpc = t0.QuadPart;
  if (g_hybrid) {
    DWORD cpu = GetCurrentProcessorNumber();
    if (cpu < 64 && g_cpu_class[cpu] < g_cpu_class_max) {
      g_ecore_win++;
      g_tot_ecore++;
    }
  }
}

// v1.11: efficiency class of each logical processor (12th-gen and later:
// P-cores class 1, E-cores 0)
static void ReadCoreClasses(char* desc, size_t n) {
  desc[0] = 0;
  DWORD len = 0;
  GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &len);
  if (!len) {
    strncpy_s(desc, n, "unavailable", _TRUNCATE);
    return;
  }
  std::vector<BYTE> buf(len);
  if (!GetLogicalProcessorInformationEx(
          RelationProcessorCore,
          (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buf[0], &len)) {
    strncpy_s(desc, n, "unavailable", _TRUNCATE);
    return;
  }
  BYTE min_c = 255, max_c = 0;
  int cores = 0;
  for (DWORD off = 0; off < len;) {
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX e =
        (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buf[off];
    if (!e->Size) break;
    if (e->Relationship == RelationProcessorCore) {
      BYTE cls =
          ((BYTE*)&e->Processor)[1];  // PROCESSOR_RELATIONSHIP.EfficiencyClass
                                      // (byte 1)
      cores++;
      if (cls < min_c) min_c = cls;
      if (cls > max_c) max_c = cls;
      for (WORD g = 0; g < e->Processor.GroupCount; g++) {
        if (e->Processor.GroupMask[g].Group != 0) continue;
        KAFFINITY m = e->Processor.GroupMask[g].Mask;
        for (int b = 0; b < 32; b++)
          if (m & ((KAFFINITY)1 << b)) g_cpu_class[b] = cls;
      }
    }
    off += e->Size;
  }
  g_cpu_class_max = max_c;
  g_hybrid = cores > 0 && min_c != max_c;
  char list[200];
  size_t L = 0;
  list[0] = 0;
  for (int b = 0; b < 32 && L + 4 < sizeof(list); b++)
    if (GetActiveProcessorCount(0) > (DWORD)b)
      L += _snprintf_s(list + L, sizeof(list) - L, _TRUNCATE, "%d",
                       g_cpu_class[b]);
  _snprintf_s(
      desc, n, _TRUNCATE,
      "%d cores, %lu logical; efficiency class per logical CPU 0..: %s; %s",
      cores, GetActiveProcessorCount(0), list,
      g_hybrid ? "HYBRID (lower class = E-core)" : "not hybrid");
}

static void FrameTimingBase(void)  // v1.11: start a timing window (main thread)
{
  QueryPerformanceCounter(&g_win_qpc);
  CpuNow(&g_win_cycles, &g_win_thread100ns, &g_win_proc100ns);
  g_cpu_base = true;
  g_pres_win = g_pres_other = g_ecore_win = 0;
  g_frame_intervals = 0;
  g_pres_ms_sum = g_pres_ms_max = g_frame_ms_sum = g_frame_ms_max = 0;
}

// Once per second on the game thread: writes the X3Perf.log row (frame, walk,
// cache, collision, controller, safety counters), the 10 s collide-log line and
// the shot-counter line, then resets the per-second counters.
static void FlushWindow(ULONGLONG now) {
  if (g_frames == 0) {
    g_window_start = now;
    FrameTimingBase();
    return;
  }
  double ft_win = -1, ft_cyc = -1, ft_thr = -1, ft_proc = -1;
  if (g_frame_timing && g_cpu_base) {
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    ULONG64 cyc;
    ULONGLONG thr, prc;
    CpuNow(&cyc, &thr, &prc);
    ft_win = (double)(q.QuadPart - g_win_qpc.QuadPart) * 1000.0 /
             (double)g_qpf.QuadPart;
    ft_cyc = g_tsc_per_ms > 0 && cyc
                 ? (double)(cyc - g_win_cycles) / g_tsc_per_ms
                 : -1;
    ft_thr = thr ? (double)(thr - g_win_thread100ns) / 10000.0 : -1;
    ft_proc = prc ? (double)(prc - g_win_proc100ns) / 10000.0 : -1;
  }
  double secs = (now - g_start_tick) / 1000.0;
  double self_ms =
      g_tsc_per_ms > 0 ? (double)g_self_ticks_sum / g_tsc_per_ms / g_frames : 0;
  ULONG chg_total = 0;
  ULONGLONG rel_tot = 0, irr_tot = 0;  // v1.6/v1.7
  for (int i = 0; i < kNumChg; i++) {
    chg_total += g_chg_calls[i];
    rel_tot += g_chg_relevant[i];
    irr_tot += g_chg_irrelevant[i];
  }
  Log(g_log,
      "%.1f,%s,%lu,%.3f,%.3f,%.0f,%.0f,%lu,%lu,%lu,%lu,%.3f,%.3f,%s,%d,%.0f,%"
      "I64u,%I64u,%ld,%I64u,"
      "%d,%lu,%lu,%lu,%lu,%lu,%lu,%.0f,%.0f,%lu,%I64u,%I64u,%lu,%lu,%lu,%.3f,%"
      "lu,%lu,%.3f,%.3f,%lu,%lu,%lu,%lu,%d,"
      "%d,%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%ld,%d,%lu,%lu,%lu,%.3f,%lu,%d,%lu,%"
      "lu,%d,%lu,%lu,%lu,%lu,%lu,%lu,"
      "%d,%lu,%.3f,%.3f,%.3f,%.3f,%.1f,%.1f,%.1f,%.1f,%lu,%d,%lu,%d,%lu,%lu,%"
      "lu,%lu,"
      "%d,%lu,%.3f,%.3f,%.0f,%.0f,%lu,"
      "%lu,%.3f,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,"
      "%d,%lu,%.3f,%lu,%lu,%lu,%lu,%lu,"
      "%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,"
      "%lu,%lu,%lu,%lu,%lu\n",
      secs, kModeNames[g_frame_mode], g_frames, g_ms_sum / g_frames, g_ms_max,
      (double)g_visits_sum / g_frames, (double)g_active_sum / g_frames,
      g_cmp_frames, g_cmp_mismatch_frames, g_cmp_skipped, g_fallbacks, self_ms,
      g_frame_mode == kModeReplacement ? g_ms_sum / g_frames - self_ms : 0.0,
      kMathNames[g_math_active], (int)g_math_compare_active,
      g_slerp_frames ? (double)g_slerp_sum / g_slerp_frames : 0.0, g_mc_calls,
      g_mc_diff_values, g_mc_max_diff, g_mc_over1, (int)(g_census && g_chg_ok),
      g_cen_frames, g_cen_hits, g_cen_rebuilds, g_cen_resumes, g_cen_uncovered,
      g_cen_skipped,
      g_cen_frames ? (double)g_cen_cache_sum / g_cen_frames : 0.0,
      g_cen_frames ? (double)g_cen_actual_sum / g_cen_frames : 0.0,
      chg_total - g_chg_window_base, rel_tot - g_rel_window_base,
      irr_tot - g_irr_window_base, g_cen_stack_checks, g_cen_stack_mismatches,
      g_proj_frames,
      (g_proj_frames && g_tsc_per_ms > 0)
          ? (double)g_proj_ticks / g_tsc_per_ms / g_proj_frames
          : 0.0,
      g_cen_parent_mismatches, g_cf_frames,
      g_cf_frames ? g_cf_ms_sum / g_cf_frames : 0.0,
      g_full_frames ? g_full_ms_sum / g_full_frames : 0.0, g_cf_root_fallbacks,
      g_cf_resumes, g_safety_checks, g_safety_fails, (int)g_cache_broken,
      g_key_ok ? g_key_fast * (1 + 2 * g_key_hint + 4 * g_key_prefetch) : -1,
      g_key_compare,  // v1.9.1: 0 Original, 1+2 hint+4 prefetch
      g_ks_calls, g_ks_no_slot, g_ks_hit_same, g_ks_hit_next, g_ks_miss,
      g_ks_cmp, g_ks_cmp_bad, LiveNodeCount(), g_ms_ok ? g_ms_fast : -1,
      g_ms_steps, g_ms_skipped, g_tf_calls,
      (g_tf_calls && g_tsc_per_ms > 0)
          ? (double)(((ULONGLONG)g_tf_sum_hi << 32) | g_tf_sum_lo) /
                g_tsc_per_ms / g_tf_calls
          : 0.0,
      g_pf_dist, g_loose_ok ? g_loose_skip : -1, g_loose_visits,
      g_scene_visits,  // v1.9.8 / v1.9.9
      g_new_ok ? g_partial_create : -1, g_new_win, g_new_active_win,
      g_create_only_win, g_shadow_ok_win, g_shadow_bad_win, g_shadow_fb_win,
      g_pres_ok && g_frame_timing ? 1 : 0, g_pres_win,
      g_frame_intervals ? g_frame_ms_sum / g_frame_intervals : 0.0,
      g_frame_ms_max, g_pres_win ? g_pres_ms_sum / g_pres_win : 0.0,
      g_pres_ms_max, ft_win, ft_cyc, ft_thr, ft_proc, g_ecore_win,
      (int)g_hybrid, g_pres_other, g_pend_mode, g_pend_count_last,
      g_pend_pruned_win, g_pend_unsafe_win, g_pend_extra_win, g_col_ok ? 1 : 0,
      g_col_calls_win, g_col_calls_win ? g_col_ms_sum / g_col_calls_win : 0.0,
      g_col_ms_max,  // v1.13 (v1.14: per normal call)
      g_sp_calls_win ? (double)g_sp_pairs_win / g_sp_calls_win
                     : 0.0,  // v1.14: pairs per shadow call
      g_col_obj_samples ? (double)g_col_obj_sum / g_col_obj_samples : 0.0,
      g_col_obj_max, g_sp_calls_win,
      g_sp_calls_win ? g_sp_ms_sum / g_sp_calls_win : 0.0, g_sp_pairs_win,
      g_sp_geo_win, g_sp_flag_win, g_sp_no_pred_win, g_sp_unknown_win,
      g_sp_stale_diff_win, g_sp_stale_unsafe_win, g_col_model_unsafe_win,
      g_col_gen_pass_win, g_sp_unsafe1_win, g_col_mode, g_sk_calls_win,
      g_sk_calls_win ? g_sk_ms_sum / g_sk_calls_win : 0.0, g_sk_skipped_win,
      g_sk_handed_win, g_sk_end_win, g_sk_resync_win, g_sk_live_win,
      g_oc_loops_win, g_oc_match_win, g_oc_start_miss_win, g_oc_new_tail_win,
      g_oc_new_mid_win, g_oc_ahead_win, g_oc_behind_win, g_oc_other_win,
      g_sk_trust_win, g_sk_fallback_win, g_sk_fall_prev_win, g_sk_fall_tail_win,
      g_sk_hash_win);  // v1.17, v1.17.1
  g_sk_trust_win = g_sk_fallback_win = g_sk_fall_prev_win = g_sk_fall_tail_win =
      g_sk_hash_win = 0;
  g_oc_loops_win = g_oc_match_win = g_oc_start_miss_win = g_oc_new_tail_win =
      g_oc_new_mid_win = g_oc_ahead_win = g_oc_behind_win = g_oc_other_win = 0;
  g_sk_calls_win = g_sk_skipped_win = g_sk_handed_win = g_sk_end_win =
      g_sk_resync_win = g_sk_live_win = 0;
  g_sk_ms_sum = 0;
  g_sp_calls_win = g_sp_pairs_win = g_sp_geo_win = g_sp_flag_win =
      g_sp_no_pred_win = g_sp_unknown_win = 0;
  g_sp_stale_diff_win = g_sp_stale_unsafe_win = g_col_model_unsafe_win =
      g_col_gen_pass_win = 0;
  g_sp_ms_sum = 0;
  g_sp_unsafe1_win = 0;
  g_pend_pruned_win = g_pend_unsafe_win = g_pend_extra_win = 0;
  g_col_calls_win = g_col_pairs_win = g_col_obj_samples = g_col_obj_sum =
      g_col_obj_max = 0;
  g_col_ms_sum = g_col_ms_max = 0;
  ColLogTick(now);
  ShotTick(now);
  FrameTimingBase();
  g_new_win = g_new_active_win = g_create_only_win = g_shadow_ok_win =
      g_shadow_bad_win = g_shadow_fb_win = 0;
  g_tot_loose_visits += g_loose_visits;
  g_loose_visits = 0;
  g_tot_scene_visits += g_scene_visits;
  g_scene_visits = 0;
  g_tf_calls = 0;
  g_tf_sum_lo = g_tf_sum_hi = 0;
  g_tot_ms_steps += g_ms_steps;
  g_tot_ms_skipped += g_ms_skipped;
  g_ms_steps = g_ms_skipped = 0;
  g_tot_ks_calls += g_ks_calls;
  g_tot_ks_hit += g_ks_hit_same + g_ks_hit_next;
  g_tot_ks_miss += g_ks_miss;
  g_tot_ks_cmp += g_ks_cmp;
  g_tot_ks_cmp_bad += g_ks_cmp_bad;
  g_ks_calls = g_ks_no_slot = g_ks_hit_same = g_ks_hit_next = g_ks_miss =
      g_ks_cmp = g_ks_cmp_bad = 0;
  g_cen_parent_mismatches = 0;
  g_cf_frames = g_cf_root_fallbacks = g_cf_resumes = g_safety_checks =
      g_safety_fails = 0;
  g_cf_ms_sum = g_full_ms_sum = 0;
  g_full_frames = 0;
  g_chg_window_base = chg_total;
  g_rel_window_base = rel_tot;
  g_irr_window_base = irr_tot;
  g_frames = 0;
  g_ms_sum = 0;
  g_ms_max = 0;
  g_visits_sum = g_active_sum = 0;
  g_self_ticks_sum = 0;
  g_cmp_frames = g_cmp_mismatch_frames = g_cmp_skipped = g_fallbacks = 0;
  g_slerp_sum = 0;
  g_slerp_frames = 0;
  g_mc_calls = g_mc_diff_values = g_mc_over1 = 0;
  g_mc_max_diff = 0;
  g_cen_frames = g_cen_hits = g_cen_rebuilds = g_cen_resumes = g_cen_uncovered =
      g_cen_skipped = 0;
  g_cen_cache_sum = g_cen_actual_sum = 0;
  g_proj_frames = 0;
  g_proj_ticks = 0;
  g_cen_stack_checks = g_cen_stack_mismatches = 0;
  g_window_start = now;
}

// v1.2: Ctrl+Shift+F9 cycles the allowed modes; switches only between frames
// v1.3: Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT directly (A/B timing)
static bool g_hotkey2_down;
static BOOL CALLBACK FindGameWindow(HWND w, LPARAM) {
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  if (pid == GetCurrentProcessId() && IsWindowVisible(w) &&
      GetWindow(w, GW_OWNER) == NULL) {
    g_game_wnd = w;
    return FALSE;
  }
  return TRUE;
}
// v1.5: window title shows both walk mode and math path
static void UpdateTitle(void) {
  if (!g_game_wnd) {
    EnumWindows(FindGameWindow, 0);
    if (g_game_wnd)
      GetWindowTextA(g_game_wnd, g_base_title, sizeof(g_base_title));
  }
  if (!g_game_wnd) return;
  char t[400], math[40];
  if (g_math_path == kMathAuto)
    _snprintf_s(math, sizeof(math), _TRUNCATE, "AUTO-%s",
                kMathNames[g_math_active]);
  else
    _snprintf_s(math, sizeof(math), _TRUNCATE, "%s", kMathNames[g_math_path]);
  _snprintf_s(
      t, sizeof(t), _TRUNCATE, "%s [X3Perf: Walk %s | Math %s%s | Keys %s%s]",
      g_base_title, kModeNames[g_mode], math,
      g_math_compare_active ? " (compare)" : "",
      !g_key_ok     ? "off"
      : !g_key_fast ? "Original"
      : g_key_hint  ? (g_key_prefetch ? "Fast hint+prefetch" : "Fast hint")
                    : (g_key_prefetch ? "Fast prefetch" : "Fast slots"),
      g_key_ok && g_key_compare ? " (compare)" : "");
  SetWindowTextA(g_game_wnd, t);
}

static void SwitchMode(
    ULONGLONG now, int next)  // v1.3: walk mode, shared by both walk hotkeys
{
  FlushWindow(now);  // close the window under the old mode
  g_mode = next;
  Log(g_log, "# %.1f s: mode switched to %s\n", (now - g_start_tick) / 1000.0,
      kModeNames[g_mode]);
  UpdateTitle();
  char say[64];
  _snprintf_s(say, sizeof(say), _TRUNCATE, "Walk: %s", kWalkSpoken[g_mode]);
  Announce(say, g_mode);
}
static void SwitchMath(ULONGLONG now, int next) {
  FlushWindow(now);
  g_math_path = next;
  g_math_active = ResolvePath(next);
  Log(g_log, "# %.1f s: math path %s (running %s)\n",
      (now - g_start_tick) / 1000.0, kMathNames[g_math_path],
      kMathNames[g_math_active]);
  UpdateTitle();
  char say[64];
  MathSpoken(say, sizeof(say));
  Announce(say, 10);
}

// ---- v1.18.1: controller check (XInputGetState)
// ---------------------------------------------- 1.18's profile: the game calls
// XInputGetState (XINPUT1_3 ordinal 2, through the thunk at 0x4FB456 = jmp
// [0x532304]) from three places; with no controller connected each call makes
// XInput scan the registry and devices (RegOpenKeyEx, DeviceIoControl,
// SetupAPI), ~0.15-0.2 ms per frame in calm, and the same scan is what the game
// spun on while it was in the background. The IAT slot is pointed at
// Hook_XInputGetState, which always counts and times the real call
// (X3Perf-input.log).
//   XInputMode 0 OFF    : every call goes to XInput (measured only)
//   XInputMode 1 SHADOW : every call goes to XInput; counts the calls the cache
//   WOULD have answered
//                         and how often XInput said "connected" when the cache
//                         would have said "not connected" (= how late a newly
//                         plugged-in controller would be seen)
//   XInputMode 2 ON     : after XInput reports ERROR_DEVICE_NOT_CONNECTED for a
//   slot, that slot
//                         answers ERROR_DEVICE_NOT_CONNECTED by itself (state
//                         untouched) until XInputRetryMs has passed, then asks
//                         XInput again. A connected controller is never cached:
//                         every call for it goes to XInput.
// Also counted: failed calls that wrote to the caller's state buffer (the cache
// never writes; the game zeroes the buffer before two of the three calls and
// ignores it on failure in the third).
static const DWORD kIatXInputGetState = 0x00532304;
static const DWORD kAddrXInputThunk = 0x004FB456;
static const BYTE kSigXInputThunk[] = {0xFF, 0x25, 0x04, 0x23, 0x53, 0x00};
static const DWORD kXInputCalls[3] = {0x004CE458, 0x004D420B,
                                      0x004D5DE4};  // call 0x4FB456
static const char* kXInputModeNames[3] = {"OFF", "SHADOW", "ON"};
typedef DWORD(WINAPI* XInputGetState_t)(DWORD, void*);
static XInputGetState_t g_xin_real;
static bool g_xin_ok;
static int g_xin_mode = 2, g_xin_retry_ms = 1000;
static FILE* g_xin_log;
static ULONGLONG
    g_xin_last_ask[4];  // tick of the last real call that said "not connected"
static bool
    g_xin_absent[4];    // last real answer for the slot was "not connected"
static DWORD g_xc[16];  // per-second counters (indices below)
enum {
  kXcCalls,
  kXcReal,
  kXcCached,
  kXcOk,
  kXcNc,
  kXcOther,
  kXcWould,
  kXcLate,
  kXcWrote,
  kXcS0,
  kXcS1,
  kXcS2,
  kXcSx,
  kXcBadidx,
  kXcN
};
static unsigned __int64 g_xc_ticks, g_xc_max;
static unsigned __int64 g_xt[kXcN], g_xt_ticks;  // session totals
static ULONGLONG g_xc_last;

static void XinFlush(ULONGLONG now) {
  if (g_xin_log) {
    double ms = g_tsc_per_ms > 0 ? (double)g_xc_ticks / g_tsc_per_ms : 0;
    double mx = g_tsc_per_ms > 0 ? (double)g_xc_max * 1000.0 / g_tsc_per_ms : 0;
    fprintf(g_xin_log,
            "%.1f,%s,%lu,%lu,%lu,%lu,%lu,%lu,%.3f,%.1f,%lu,%lu,%lu,%lu,%lu,%lu,"
            "%lu,%lu\n",
            (now - g_start_tick) / 1000.0, kXInputModeNames[g_xin_mode],
            g_xc[kXcCalls], g_xc[kXcReal], g_xc[kXcCached], g_xc[kXcOk],
            g_xc[kXcNc], g_xc[kXcOther], ms, mx, g_xc[kXcWould], g_xc[kXcLate],
            g_xc[kXcWrote], g_xc[kXcS0], g_xc[kXcS1], g_xc[kXcS2], g_xc[kXcSx],
            g_xc[kXcBadidx]);
    fflush(g_xin_log);
  }
  for (int i = 0; i < kXcN; i++) {
    g_xt[i] += g_xc[i];
    g_xc[i] = 0;
  }
  g_xt_ticks += g_xc_ticks;
  g_xc_ticks = 0;
  g_xc_max = 0;
  g_xc_last = now;
}

static DWORD WINAPI Hook_XInputGetState(DWORD idx, void* state) {
  DWORD site = (DWORD)_ReturnAddress();
  ULONGLONG now = GetTickCount64();
  g_xc[kXcCalls]++;
  g_xc[site == kXInputCalls[0] + 5   ? kXcS0
       : site == kXInputCalls[1] + 5 ? kXcS1
       : site == kXInputCalls[2] + 5 ? kXcS2
                                     : kXcSx]++;
  bool cache_would_answer = false;
  if (idx < 4)
    cache_would_answer = g_xin_absent[idx] &&
                         now - g_xin_last_ask[idx] < (ULONGLONG)g_xin_retry_ms;
  else
    g_xc[kXcBadidx]++;
  DWORD r;
  if (cache_would_answer && g_xin_mode == 2) {
    g_xc[kXcCached]++;
    g_xc[kXcNc]++;
    r = ERROR_DEVICE_NOT_CONNECTED;
  } else {
    BYTE before[16];
    bool have = false;
    if (state) __try {
        memcpy(before, state, 16);
        have = true;
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
    unsigned __int64 t0 = __rdtsc();
    r = g_xin_real(idx, state);
    unsigned __int64 dt = __rdtsc() - t0;
    g_xc[kXcReal]++;
    g_xc_ticks += dt;
    if (dt > g_xc_max) g_xc_max = dt;
    if (r == ERROR_SUCCESS)
      g_xc[kXcOk]++;
    else if (r == ERROR_DEVICE_NOT_CONNECTED)
      g_xc[kXcNc]++;
    else
      g_xc[kXcOther]++;
    if (r != ERROR_SUCCESS && have) __try {
        if (memcmp(before, state, 16)) g_xc[kXcWrote]++;
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
    if (cache_would_answer) {
      g_xc[kXcWould]++;  // SHADOW / OFF: the cache would have answered this one
      if (r != ERROR_DEVICE_NOT_CONNECTED)
        g_xc[kXcLate]++;  // ... and would have been wrong
    } else if (idx < 4) {
      // a call the cache would also have made: it sets the cache's state
      g_xin_absent[idx] = r == ERROR_DEVICE_NOT_CONNECTED;
      g_xin_last_ask[idx] = now;
    }
  }
  if (now - g_xc_last >= 1000) XinFlush(now);
  return r;
}

static bool XinCheck(void) {
  if (!BytesMatch(kAddrXInputThunk, kSigXInputThunk, sizeof(kSigXInputThunk))) {
    Log(g_log, "# controller check: bytes at 0x4FB456 differ - not hooked\n");
    return false;
  }
  for (int k = 0; k < 3; k++) {
    BYTE sig[5];
    sig[0] = 0xE8;
    *(DWORD*)(sig + 1) = kAddrXInputThunk - (kXInputCalls[k] + 5);
    if (!BytesMatch(kXInputCalls[k], sig, 5)) {
      Log(g_log, "# controller check: call at %08lX differs - not hooked\n",
          kXInputCalls[k]);
      return false;
    }
  }
  HMODULE xi = GetModuleHandleA("XINPUT1_3.dll"), owner = NULL;
  DWORD cur = *(DWORD*)kIatXInputGetState;
  FARPROC want = xi ? GetProcAddress(xi, (LPCSTR)2) : NULL;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     (LPCSTR)cur, &owner);
  if (!xi || owner != xi || (DWORD)want != cur) {
    Log(g_log,
        "# controller check: import slot 0x532304 = %08lX (XINPUT1_3 %p, "
        "ordinal 2 %p) - not hooked\n",
        cur, xi, want);
    return false;
  }
  g_xin_real = (XInputGetState_t)cur;
  return true;
}
static bool XinPatch(void) {
  DWORD old;
  if (!VirtualProtect((void*)kIatXInputGetState, 4, PAGE_READWRITE, &old))
    return false;
  InterlockedExchange((volatile LONG*)kIatXInputGetState,
                      (LONG)(DWORD)&Hook_XInputGetState);
  VirtualProtect((void*)kIatXInputGetState, 4, old, &old);
  return true;
}

static void PollHotkey(ULONGLONG now) {
  bool mods = (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
              (GetAsyncKeyState(VK_SHIFT) & 0x8000);
  bool down = mods && (GetAsyncKeyState(VK_F9) & 0x8000);
  if (down && !g_hotkey_down) {
    int next = (g_mode + 1) % 4;  // v1.7.5: + CACHED
    if (next == kModeReplacement && !g_allow_replacement) next = kModeOriginal;
    if (next == kModeCached && !(g_allow_cache && g_allow_replacement))
      next = kModeOriginal;
    SwitchMode(now, next);
  }
  g_hotkey_down = down;
  static bool down7prev;  // v1.7.5: REPLACEMENT <-> CACHED
  bool down7 = mods && (GetAsyncKeyState(VK_F7) & 0x8000);
  if (down7 && !down7prev && g_allow_cache && g_allow_replacement)
    SwitchMode(now, g_mode == kModeCached ? kModeReplacement : kModeCached);
  down7prev = down7;
  bool down2 = mods && (GetAsyncKeyState(VK_F10) & 0x8000);
  if (down2 && !g_hotkey2_down && g_allow_replacement)
    SwitchMode(now,
               g_mode == kModeReplacement ? kModeOriginal : kModeReplacement);
  g_hotkey2_down = down2;
  if (g_xin_ok) {  // v1.18.1: controller check
    static bool down_ins_prev;
    bool down_ins = mods && (GetAsyncKeyState(VK_INSERT) & 0x8000);
    if (down_ins && !down_ins_prev) {
      FlushWindow(now);
      XinFlush(now);
      g_xin_mode = g_xin_mode == 1 ? 2 : g_xin_mode == 2 ? 0 : 1;
      Log(g_log, "# %.1f s: controller check %s\n",
          (now - g_start_tick) / 1000.0, kXInputModeNames[g_xin_mode]);
      if (g_xin_log) {
        fprintf(g_xin_log, "# %.1f s: controller check %s\n",
                (now - g_start_tick) / 1000.0, kXInputModeNames[g_xin_mode]);
        fflush(g_xin_log);
      }
      Announce(g_xin_mode == 2   ? "Controller: on"
               : g_xin_mode == 1 ? "Controller: shadow"
                                 : "Controller: off",
               11);
    }
    down_ins_prev = down_ins;
  }
  if (g_key_ok) {  // v1.9: key search
    static bool down6prev, down5prev;
    bool down6 = mods && (GetAsyncKeyState(VK_F6) & 0x8000);
    if (down6 && !down6prev) {
      FlushWindow(now);
      g_key_fast = !g_key_fast;
      Log(g_log, "# %.1f s: key search %s\n", (now - g_start_tick) / 1000.0,
          g_key_fast ? "FAST" : "ORIGINAL");
      UpdateTitle();
      Announce(g_key_fast ? "Keys: Fast" : "Keys: Original", 11);
    }
    down6prev = down6;
    bool down5 = mods && (GetAsyncKeyState(VK_F5) & 0x8000);
    if (down5 && !down5prev) {
      FlushWindow(now);
      g_key_compare = !g_key_compare;
      Log(g_log, "# %.1f s: key compare %s\n", (now - g_start_tick) / 1000.0,
          g_key_compare ? "ON" : "OFF");
      UpdateTitle();
      Announce(g_key_compare ? "Key compare on" : "Key compare off", 11);
    }
    down5prev = down5;
    static bool down4prev;  // v1.9.2: hint on/off inside Fast
    bool down_f4 = mods && (GetAsyncKeyState(VK_F4) & 0x8000);
    if (down_f4 && !down4prev) {
      FlushWindow(now);
      g_partial_create = g_partial_create == 1   ? 2
                         : g_partial_create == 2 ? 0
                                                 : 1;  // v1.10 (was: key hint)
      Log(g_log, "# %.1f s: partial create %s\n", (now - g_start_tick) / 1000.0,
          g_partial_create == 2   ? "ON"
          : g_partial_create == 1 ? "SHADOW"
                                  : "OFF");
      Announce(g_partial_create == 2   ? "Create: on"
               : g_partial_create == 1 ? "Create: shadow"
                                       : "Create: off",
               11);
    }
    down4prev = down_f4;
    static bool down1prev;  // v1.12: pending check mode
    bool down_f1 = mods && (GetAsyncKeyState(VK_F1) & 0x8000);
    if (down_f1 && !down1prev) {
      FlushWindow(now);
      g_pend_mode = g_pend_mode == 1 ? 2 : g_pend_mode == 2 ? 0 : 1;
      Log(g_log, "# %.1f s: pending check %s\n", (now - g_start_tick) / 1000.0,
          g_pend_mode == 1   ? "NEW"
          : g_pend_mode == 2 ? "CHECK"
                             : "OLD");
      Announce(g_pend_mode == 1   ? "Pending: new"
               : g_pend_mode == 2 ? "Pending: check"
                                  : "Pending: old",
               11);
    }
    down1prev = down_f1;
    static bool down12prev;  // v1.15: collision mode
    bool down_f12 = mods && (GetAsyncKeyState(VK_F12) & 0x8000);
    if (down_f12 && !down12prev && g_col_ok) {
      FlushWindow(now);
      g_col_mode = g_col_mode == 2 ? 1 : g_col_mode == 1 ? 0 : 2;
      Log(g_log, "# %.1f s: collision %s\n", (now - g_start_tick) / 1000.0,
          g_col_mode == 2   ? "ON (skip)"
          : g_col_mode == 1 ? "SHADOW"
                            : "OFF");
      Announce(g_col_mode == 2   ? "Collision: on"
               : g_col_mode == 1 ? "Collision: shadow"
                                 : "Collision: off",
               11);
    }
    down12prev = down_f12;
    static ULONGLONG last_ab;  // v1.15.2: automatic on <-> off
    if (g_col_ab_secs > 0 && g_col_ok) {
      if (!last_ab) last_ab = now;
      if (now - last_ab >= (ULONGLONG)g_col_ab_secs * 1000) {
        last_ab = now;
        FlushWindow(now);
        g_col_mode = g_col_mode == 2 ? 0 : 2;
        Log(g_log, "# %.1f s: collision %s (automatic A/B)\n",
            (now - g_start_tick) / 1000.0,
            g_col_mode == 2 ? "ON (skip)" : "OFF");
      }
    }
  }
  if (g_loose_ok) {  // v1.9.8: loose list Skip <-> Walk (F2 was distance
                     // in 1.9.7)
    static bool down2prev;
    bool down_f2 = mods && (GetAsyncKeyState(VK_F2) & 0x8000);
    if (down_f2 && !down2prev) {
      FlushWindow(now);
      g_loose_skip = g_loose_skip == 2   ? 1
                     : g_loose_skip == 1 ? 0
                                         : 2;  // v1.9.9: all -> loose -> off
      if (!g_scenes_ok && g_loose_skip == 2) g_loose_skip = 1;
      Log(g_log, "# %.1f s: skip %s\n", (now - g_start_tick) / 1000.0,
          g_loose_skip == 2   ? "ALL"
          : g_loose_skip == 1 ? "LOOSE ONLY"
                              : "OFF");
      Announce(g_loose_skip == 2   ? "Skip: all"
               : g_loose_skip == 1 ? "Skip: loose"
                                   : "Skip: off",
               11);
    }
    down2prev = down_f2;
  }
  if (g_ms_ok) {  // v1.9.4: ms event loop
    static bool down3prev;
    bool down_f3 = mods && (GetAsyncKeyState(VK_F3) & 0x8000);
    if (down_f3 && !down3prev) {
      FlushWindow(now);
      g_ms_fast = !g_ms_fast;
      Log(g_log, "# %.1f s: ms loop %s\n", (now - g_start_tick) / 1000.0,
          g_ms_fast ? "FAST" : "ORIGINAL");
      UpdateTitle();
      Announce(g_ms_fast ? "Loop: Fast" : "Loop: Original", 11);
    }
    down3prev = down_f3;
  }
  if (!g_math_ok) return;
  bool down3 =
      mods && (GetAsyncKeyState(VK_F11) & 0x8000);  // v1.5: cycle math path
  if (down3 && !g_hotkey3_down) {
    int next = g_math_path;
    do {
      next = (next + 1) % 5;
    } while (!PathAvailable(next));
    SwitchMath(now, next);
  }
  g_hotkey3_down = down3;
  bool down4 =
      mods && (GetAsyncKeyState(VK_F8) & 0x8000);  // v1.5: toggle math compare
  if (down4 && !g_hotkey4_down) {
    FlushWindow(now);
    g_math_compare = !g_math_compare;
    g_math_compare_active = g_math_compare;
    Log(g_log, "# %.1f s: math compare %s\n", (now - g_start_tick) / 1000.0,
        g_math_compare ? "ON" : "OFF");
    UpdateTitle();
    Announce(g_math_compare ? "Math compare on" : "Math compare off", 10);
  }
  g_hotkey4_down = down4;
}

static void __cdecl Hook_Driver(void) {
  ULONGLONG now = GetTickCount64();
  static bool labelled =
      false;  // v1.3.1/v1.5: label the window and announce on the first frame
  if (!labelled) {
    labelled = true;
    UpdateTitle();
    char say[256], math[64];
    MathSpoken(math, sizeof(math));
    _snprintf_s(
        say, sizeof(say), _TRUNCATE,
        "X 3 Perf 1 point 19 point 3 ready. Walk: %s. %s.%s%s%s%s%s%s%s%s%s%s",
        kWalkSpoken[g_mode], g_math_ok ? math : "Math: off",
        g_math_ok && g_math_compare_active ? " Compare on." : "",
        (g_census && g_chg_ok) ? " Cache compare on." : " Cache compare off.",
        !g_key_ok    ? " Keys: off."
        : g_key_fast ? (g_key_compare ? " Keys: Fast, compare on."
                        : g_key_hint  ? " Keys: Fast. Hint on."
                                      : " Keys: Fast. Hint off.")
                     : (g_key_compare ? " Keys: Original, compare on."
                                      : " Keys: Original."),
        !g_ms_ok    ? " Loop: off."
        : g_ms_fast ? " Loop: Fast."
                    : " Loop: Original.",
        !g_loose_ok         ? " Skip: unavailable."
        : g_loose_skip == 2 ? " Skip: all."
        : g_loose_skip == 1 ? " Skip: loose."
                            : " Skip: off.",
        !g_new_ok               ? " Create: unavailable."
        : g_partial_create == 2 ? " Create: on."
        : g_partial_create == 1 ? " Create: shadow."
                                : " Create: off.",
        g_pres_ok && g_frame_timing ? " Frame timing on."
                                    : " Frame timing off.",
        g_pend_mode == 1   ? " Pending: new."
        : g_pend_mode == 2 ? " Pending: check."
                           : " Pending: old.",
        !g_col_ok         ? " Collision: unavailable."
        : g_col_mode == 2 ? " Collision: on."
        : g_col_mode == 1 ? " Collision: shadow."
                          : " Collision: off.",  // v1.13-v1.15
        !g_xin_ok         ? " Controller: unavailable."
        : g_xin_mode == 2 ? " Controller: on."
        : g_xin_mode == 1 ? " Controller: shadow."
                          : " Controller: off.");
    Announce(say, g_mode);
  }
  PollHotkey(now);
  if (!g_main_tid) {  // v1.7.2 / v1.8; v1.11: id always (frame timing)
    g_main_tid = GetCurrentThreadId();
    if (g_writer_trace || g_profile)
      g_main_thread = OpenThread(
          THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT,
          FALSE, g_main_tid);
    FrameTimingBase();  // v1.11: first window starts here
  }
  if (g_writer_trace) FlushHits(now);
  if (g_mode != g_frame_mode) {
    FlushWindow(now);
    g_frame_mode = g_mode;
  }
  g_frame_no++;
  g_slerp_sum += g_slerp_calls;
  g_slerp_frames++;
  g_slerp_calls = 0;  // v1.5: rotation calls per frame

  // v1.7: census set-up. dirty_mask = hooks that said "dirty" since the last
  // walk started.
  bool shadow_frame = false;
  {
    LONG c = g_new_n;
    bool over = g_new_overflow != 0;
    if (c > kNewMax) {
      c = kNewMax;
      over = true;
    }
    if (c > 0 || over) {
      g_new_win += (DWORD)c;
      g_tot_new += (ULONGLONG)c;
      if (g_partial_create > 0 && g_new_ok) {
        if (over || AnyNewActive(c)) {
          g_chg_dirty[4] = 1;
          g_new_active_win++;
          g_tot_new_active++;
        } else {
          g_create_only_win++;
          g_tot_create_only++;
          if (g_partial_create == 1) shadow_frame = true;
        }
      }
    }
    g_new_n = 0;
    g_new_overflow = 0;
  }
  DWORD dirty_mask = g_chg_ok ? TakeMask(g_chg_dirty) : 0;
  if (shadow_frame)
    dirty_mask |= kShadowBit;  // v1.10: full frame, checked in CensusCheck
  DWORD called_mask = g_chg_ok ? TakeMask(g_chg_called) : 0;
  if (g_force_dirty) {
    dirty_mask |= 0x80000000u;
    g_force_dirty = 0;
  }  // v1.7.5: cached frame fell back
  bool cached_mode = g_frame_mode == kModeCached && !g_cache_broken;
  bool safety = cached_mode && g_safety_every > 0 &&
                (g_safety_pending || (g_frame_no % g_safety_every) == 0);
  g_frame_cached = cached_mode && g_chg_ok && g_cache_valid && g_rel_valid &&
                   !dirty_mask && !safety;
  g_cf_fallback = false;
  g_c_root_idx = 0;
  g_census_on = g_census && g_chg_ok && !g_frame_cached &&
                (g_frame_mode == kModeReplacement ||
                 g_frame_mode == kModeCached);  // recording (full frames)
  g_diag_on = g_census_on && g_frame_mode == kModeReplacement;
  g_actual.clear();
  g_frame_roots.clear();
  g_frame_fallback = false;
  g_walk_dirty_new = 0;
  g_resume_idx = -1;
  g_stack_sample_at =
      (g_diag_on && g_stack_every > 0 && (g_frame_no % g_stack_every) == 0)
          ? 1000
          : 0;
  if (g_census_on) RelStartBuild();
  g_pend_mode_frame = g_pend_mode;
  g_pseen_on = false;
  if (g_census_on && g_pend_mode_frame != 1) {
    g_tree_build->cur_gen++;
    g_tree_build->count = 0;
    g_tree_build->valid = true;
  }
  if (g_census_on && g_pend_mode_frame != 0) PseenBuild(g_pend_list);
  g_pend_count_last = (DWORD)g_pend_list.size();
  bool proj = false;
  if (g_diag_on && g_cache_valid && !dirty_mask && g_project_every > 0 &&
      (g_frame_no % g_project_every) == 0) {
    ProjectPass();  // before the walk, so memory is as cold as the walk sees it
    proj = true;  // this frame's walk is not timed (the pass warmed the cache)
  }
  ULONG before[kNumChg];
  for (int i = 0; i < kNumChg; i++) before[i] = g_chg_calls[i];

  g_visits = 0;
  g_active = 0;
  g_self_ticks = 0;  // v1.3.1: reset per-node timing
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  ((DriverFn)
       g_tramp_driver)();  // the driver; top-level visits go through Hook_Visit
  QueryPerformanceCounter(&t1);

  for (int i = 0; i < kNumChg; i++)
    g_chg_during_walk[i] += g_chg_calls[i] - before[i];
  if (g_frame_cached) {
    g_cf_frames++;
    g_tot_cf++;
    if (g_cf_fallback || g_c_root_idx != g_croots.size())
      g_force_dirty = 1;  // rebuild next frame
  } else if (g_census_on) {
    CensusCheck(dirty_mask, called_mask, safety);
    g_safety_pending = safety && (dirty_mask != 0 ||
                                  !g_cache_valid);  // retry until a clean frame
    if (g_pend_mode_frame != 1) {
      if (!g_frame_fallback)
        TreeSwap();
      else
        g_tree_valid = false;
    }  // v1.7.3 (v1.12: modes 0/2)
    else
      g_tree_valid = false;
  } else
    InvalidateCache();  // not recording: start fresh when census resumes
  g_census_on = false;

  double ms =
      (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
  if (!proj) {  // v1.6: projection frames are not timed
    g_frames++;
    g_ms_sum += ms;
    if (ms > g_ms_max) g_ms_max = ms;
    g_visits_sum += g_visits;
    g_active_sum += g_active;
    g_self_ticks_sum += g_self_ticks;
    if (g_frame_mode == kModeCompare) g_cmp_frames++;
    if (g_frame_cached)
      g_cf_ms_sum += ms;
    else {
      g_full_ms_sum += ms;
      g_full_frames++;
    }
  }
  if (now - g_window_start >= 1000) FlushWindow(now);
  if (now - g_last_hook_dump >= 60000) {
    g_last_hook_dump = now;
    DumpHooks((now - g_start_tick) / 1000.0);
  }
}

// ---------------------------------------------------------------------------
// Patching helpers (unchanged from 1.0)
// ---------------------------------------------------------------------------
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n) {
  MEMORY_BASIC_INFORMATION mbi;
  if (!VirtualQuery((void*)addr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
    return false;
  return memcmp((const void*)addr, sig, n) == 0;
}

static DWORD MakeTrampoline(DWORD addr, int steal) {
  BYTE* t = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE,
                                PAGE_EXECUTE_READWRITE);
  if (!t) return 0;
  memcpy(t, (void*)addr, steal);
  t[steal] = 0xE9;
  *(DWORD*)(t + steal + 1) = (addr + steal) - ((DWORD)t + steal + 5);
  FlushInstructionCache(GetCurrentProcess(), t, 32);
  return (DWORD)t;
}

// v1.6: 0x48A890 starts "test byte [eax+18h],1 / je 0x48A8CB" (short jump): the
// trampoline re-creates the test and the jump with a 32-bit offset, then
// continues.
static DWORD MakeTramp48A890(void) {
  BYTE* t = (BYTE*)VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE,
                                PAGE_EXECUTE_READWRITE);
  if (!t) return 0;
  memcpy(t, (void*)0x0048A890, 4);  // test byte ptr [eax+18h],1
  t[4] = 0x0F;
  t[5] = 0x84;  // je 0x48A8CB (rel32)
  *(DWORD*)(t + 6) = 0x0048A8CB - ((DWORD)t + 10);
  t[10] = 0xE9;  // jmp 0x48A896
  *(DWORD*)(t + 11) = 0x0048A896 - ((DWORD)t + 15);
  FlushInstructionCache(GetCurrentProcess(), t, 32);
  return (DWORD)t;
}

static bool WriteJump(DWORD addr, int steal, DWORD target) {
  DWORD old;
  if (!VirtualProtect((void*)addr, steal, PAGE_EXECUTE_READWRITE, &old))
    return false;
  BYTE* p = (BYTE*)addr;
  p[0] = 0xE9;
  *(DWORD*)(p + 1) = target - (addr + 5);
  for (int i = 5; i < steal; i++) p[i] = 0x90;
  VirtualProtect((void*)addr, steal, old, &old);
  FlushInstructionCache(GetCurrentProcess(), (void*)addr, steal);
  return true;
}

constexpr int kMaxThreads = 512;
static HANDLE g_suspended[kMaxThreads];
static int g_num_suspended;

static void ResumeAll(void) {
  for (int i = 0; i < g_num_suspended; i++) {
    ResumeThread(g_suspended[i]);
    CloseHandle(g_suspended[i]);
  }
  g_num_suspended = 0;
}

static bool InRange(DWORD eip, DWORD addr, int len) {
  return eip >= addr && eip < addr + (DWORD)len;
}

static bool SuspendOthersSafely(void) {
  g_num_suspended = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  THREADENTRY32 te;
  te.dwSize = sizeof(te);
  DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
  bool ok = true;
  if (Thread32First(snap, &te)) {
    do {
      if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
      HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE,
                            te.th32ThreadID);
      if (!h) continue;
      if (SuspendThread(h) == (DWORD)-1) {
        CloseHandle(h);
        continue;
      }
      if (g_num_suspended >= kMaxThreads) {
        ResumeThread(h);
        CloseHandle(h);
        ok = false;
        break;
      }
      g_suspended[g_num_suspended++] = h;
      CONTEXT c;
      c.ContextFlags = CONTEXT_CONTROL;
      if (GetThreadContext(h, &c)) {
        if (InRange(c.Eip, kAddrDriver, kStealDriver) ||
            InRange(c.Eip, kAddrVisit, kStealVisit) ||
            InRange(c.Eip, kAddrSlerp, kStealSlerp)) {
          ok = false;
          break;
        }  // v1.4/v1.5
        if (g_key_ok)
          for (int k = 0; k < 3 && ok; k++)
            if (InRange(c.Eip, kKeySites[k], 5)) ok = false;
        if (g_ms_ok && InRange(c.Eip, kAddrMsinc, kStealMsinc)) ok = false;
        if (g_tf_ok &&
            (InRange(c.Eip, kAddrTf0, 5) || InRange(c.Eip, kAddrTf1, 5)))
          ok = false;
        if (g_loose_ok && InRange(c.Eip, kAddrLoose, 15)) ok = false;
        if (g_scenes_ok && InRange(c.Eip, kAddrScenes, 6)) ok = false;
        if (g_new_ok)
          for (int k = 0; k < 3 && ok; k++)
            if (InRange(c.Eip, kNewSites[k], 5)) ok = false;
        if (g_pres_ok && InRange(c.Eip, kAddrPresent, 5)) ok = false;
        if (g_col_ok && (InRange(c.Eip, kSiteCollideCall, 5) ||
                         InRange(c.Eip, kAddrPairStart, 7) ||
                         InRange(c.Eip, kAddrGenPass, 7)))
          ok = false;  // v1.13 / v1.14
        if (g_chg_ok)
          for (int k = 0; k < kNumChg && ok; k++)
            if (InRange(c.Eip, kChgHooks[k].addr, kChgHooks[k].steal))
              ok = false;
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
static void PathNextToDll(char* out, size_t n, const char* name) {
  if (strchr(name, ':') || name[0] == '\\') {
    strncpy_s(out, n, name, _TRUNCATE);
    return;
  }
  GetModuleFileNameA(g_self, out, (DWORD)n);
  char* slash = strrchr(out, '\\');
  if (slash)
    slash[1] = 0;
  else
    out[0] = 0;
  strncat_s(out, n, name, _TRUNCATE);
}

static int ParseMode(const char* s) {
  if (!_stricmp(s, "CACHED")) return kModeCached;
  if (!_stricmp(s, "COMPARE")) return kModeCompare;
  if (!_stricmp(s, "REPLACEMENT")) return kModeReplacement;
  return kModeOriginal;
}

static int ParseMathPath(const char* s) {
  for (int i = 0; i < 5; i++)
    if (!_stricmp(s, kMathNames[i])) return i;
  return kMathAuto;
}

static DWORD WINAPI InstallThread(LPVOID) {
  char ini[MAX_PATH], name[MAX_PATH], path[MAX_PATH], mode_str[32],
      math_str[32];
  PathNextToDll(ini, sizeof(ini), "X3Perf.ini");
  GetPrivateProfileStringA("X3Perf", "Mode", "ORIGINAL", mode_str,
                           sizeof(mode_str), ini);
  g_allow_replacement =
      GetPrivateProfileIntA("X3Perf", "AllowReplacement", 0, ini);
  g_max_mismatch_details =
      GetPrivateProfileIntA("X3Perf", "MaxMismatchDetails", 50, ini);
  GetPrivateProfileStringA("X3Perf", "MathPath", "Auto", math_str,
                           sizeof(math_str), ini);
  g_math_compare = GetPrivateProfileIntA("X3Perf", "MathCompare", 1, ini);
  g_voice = GetPrivateProfileIntA("X3Perf", "Voice", 1, ini);
  g_census = GetPrivateProfileIntA("X3Perf", "Census", 1, ini);
  g_project_every = GetPrivateProfileIntA("X3Perf", "ProjectEvery", 10, ini);
  g_max_cache_details =
      GetPrivateProfileIntA("X3Perf", "MaxCacheDetails", 200, ini);
  g_stack_every = GetPrivateProfileIntA("X3Perf", "StackCheckEvery", 50, ini);
  g_writer_trace = GetPrivateProfileIntA("X3Perf", "WriterTrace", 1, ini);
  g_allow_cache = GetPrivateProfileIntA("X3Perf", "AllowCache", 0, ini);
  g_safety_every = GetPrivateProfileIntA("X3Perf", "SafetyEvery", 120, ini);
  g_profile = GetPrivateProfileIntA(
      "X3Perf", "Profile", 0, ini);  // v1.8 (v1.9.3: default 0; v1.11.1: 1)
  g_prof_every = GetPrivateProfileIntA("X3Perf", "ProfileEvery", 30, ini);
  if (g_prof_every < 5) g_prof_every = 5;
  g_prof_top = GetPrivateProfileIntA("X3Perf", "ProfileTop", 5000, ini);
  if (g_prof_top < 100) g_prof_top = 100;
  g_key_fast = GetPrivateProfileIntA("X3Perf", "KeyFast", 1, ini);
  g_key_hint = GetPrivateProfileIntA("X3Perf", "KeyHint", 1, ini);
  g_key_prefetch = GetPrivateProfileIntA("X3Perf", "KeyPrefetch", 1, ini);
  g_ms_fast = GetPrivateProfileIntA("X3Perf", "MsLoopFast", 1, ini);
  g_pf_dist = GetPrivateProfileIntA("X3Perf", "PrefetchDistance", 6, ini);
  g_loose_skip = GetPrivateProfileIntA(
      "X3Perf", "SkipMode", 2, ini);  // v1.9.8 LooseSkip; v1.9.9 SkipMode 0-2
  g_partial_create = GetPrivateProfileIntA("X3Perf", "PartialCreate", 2,
                                           ini);  // v1.10 (v1.11: default 2 on)
  if (g_partial_create < 0 || g_partial_create > 2) g_partial_create = 2;
  g_frame_timing = GetPrivateProfileIntA("X3Perf", "FrameTiming", 1, ini);
  g_pend_mode = GetPrivateProfileIntA("X3Perf", "PendMode", 1, ini);
  g_collide_measure = GetPrivateProfileIntA("X3Perf", "CollideMeasure", 1, ini);
  g_d3dx_count = GetPrivateProfileIntA("X3Perf", "D3DXCount", 0,
                                       ini);  // v1.13 (v1.14: default 0)
  g_col_shadow_every =
      GetPrivateProfileIntA("X3Perf", "ColShadowEvery", 8, ini);
  g_col_mode = GetPrivateProfileIntA("X3Perf", "ColMode", 2, ini);
  g_xin_mode = GetPrivateProfileIntA("X3Perf", "XInputMode", 2,
                                     ini);  // v1.18.1 (v1.18.2: default 2)
  g_xin_retry_ms = GetPrivateProfileIntA("X3Perf", "XInputRetryMs", 1000, ini);
  if (g_xin_mode < 0 || g_xin_mode > 2) g_xin_mode = 1;
  if (g_xin_retry_ms < 1) g_xin_retry_ms = 1;
  if (g_col_mode < 0 || g_col_mode > 2) g_col_mode = 2;
  g_col_ab_secs = GetPrivateProfileIntA("X3Perf", "ColABSeconds", 0, ini);
  g_col_skip_min = GetPrivateProfileIntA("X3Perf", "ColSkipMinObjects", 0,
                                         ini);  // v1.15.3 (v1.17: default 0)
  if (g_pend_mode < 0 || g_pend_mode > 2) g_pend_mode = 1;
  if (g_loose_skip < 0 || g_loose_skip > 2) g_loose_skip = 2;
  if (g_pf_dist < 1 || g_pf_dist > 64) g_pf_dist = 6;
  g_key_compare = GetPrivateProfileIntA("X3Perf", "KeyCompare", 0, ini);
  g_mode = ParseMode(mode_str);
  if (g_mode == kModeReplacement && !g_allow_replacement)
    g_mode = kModeOriginal;
  if (g_mode == kModeCached && !(g_allow_cache && g_allow_replacement))
    g_mode = kModeOriginal;
  g_frame_mode = g_mode;

  GetPrivateProfileStringA("X3Perf", "LogFile", "X3Perf.log", name,
                           sizeof(name), ini);
  PathNextToDll(path, sizeof(path), name);
  g_log = _fsopen(path, "a", _SH_DENYWR);
  GetPrivateProfileStringA("X3Perf", "CompareFile", "X3Perf-compare.log", name,
                           sizeof(name), ini);
  PathNextToDll(path, sizeof(path), name);
  g_cmp_log = _fsopen(path, "a", _SH_DENYWR);
  GetPrivateProfileStringA("X3Perf", "CacheFile", "X3Perf-cache.log", name,
                           sizeof(name), ini);
  PathNextToDll(path, sizeof(path), name);
  g_cache_log = _fsopen(path, "a", _SH_DENYWR);
  GetPrivateProfileStringA("X3Perf", "CollideFile", "X3Perf-collide.log", name,
                           sizeof(name), ini);
  PathNextToDll(path, sizeof(path), name);
  g_col_log = _fsopen(path, "a", _SH_DENYWR);
  g_shot_on = GetPrivateProfileIntA("X3Perf", "ShotCount", 1, ini) != 0;
  if (g_shot_on) {
    GetPrivateProfileStringA("X3Perf", "ShotFile", "X3Perf-shots.log", name,
                             sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_shot_log = _fsopen(path, "a", _SH_DENYWR);
  }
  GetPrivateProfileStringA("X3Perf", "InputFile", "X3Perf-input.log", name,
                           sizeof(name), ini);
  PathNextToDll(path, sizeof(path), name);
  g_xin_log = _fsopen(path, "a", _SH_DENYWR);

  SYSTEMTIME st;
  GetLocalTime(&st);
  Log(g_log,
      "# X3Perf 1.19.3 session %04d-%02d-%02d %02d:%02d:%02d, Mode=%s, "
      "AllowReplacement=%d, MathPath=%s, MathCompare=%d, Voice=%d, Census=%d, "
      "ProjectEvery=%d\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
      kModeNames[g_mode], g_allow_replacement, math_str, g_math_compare,
      g_voice, g_census, g_project_every);
  Log(g_cmp_log,
      "# X3Perf 1.19.3 compare session %04d-%02d-%02d %02d:%02d:%02d\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_cache_log,
      "# X3Perf 1.19.3 cache session %04d-%02d-%02d %02d:%02d:%02d\n", st.wYear,
      st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_col_log,
      "# X3Perf 1.19.3 collide session %04d-%02d-%02d %02d:%02d:%02d; lines: "
      "seconds,lists_max,<objects in each of the 32 lists, max per 10 s> and "
      "seconds,d3dx_calls_per_s,name=calls/s\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_shot_log,
      "# X3Perf 1.19.3 shots session %04d-%02d-%02d %02d:%02d:%02d (collision "
      "list 0, read once per pass)\n"
      "seconds,in_flight_max,new_per_s,ended_per_s,avg_lifetime_ms,max_"
      "lifetime_ms,own_ms_per_pass,new_by_type:subtype\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_xin_log,
      "# X3Perf 1.19.3 input session %04d-%02d-%02d %02d:%02d:%02d\n"
      "seconds,mode,calls,real_calls,cached,connected,not_connected,other_"
      "result,real_ms,real_us_max,"
      "would_cache,would_be_wrong,failed_call_wrote_state,site_4CE458,site_"
      "4D420B,site_4D5DE4,site_other,bad_index\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

  if ((DWORD)GetModuleHandleA(NULL) != 0x00400000) {
    Log(g_log, "# ABORT: game image not at 0x400000\n");
    return 0;
  }
  if (!BytesMatch(kAddrDriver, kSigDriver, sizeof(kSigDriver))) {
    Log(g_log,
        "# ABORT: bytes at 0x48FDF0 differ (wrong X3TC.exe build?) - nothing "
        "patched\n");
    return 0;
  }
  if (!BytesMatch(kAddrVisit, kSigVisit, sizeof(kSigVisit))) {
    Log(g_log,
        "# ABORT: bytes at 0x48FB50-0x48FB89 differ (wrong X3TC.exe build?) - "
        "nothing patched\n");
    return 0;
  }

  // v1.4/v1.5: CPU features and math path
  DetectCpu();
  Log(g_log,
      "# CPU: SSE=%d SSE2=%d SSE3=%d SSE4.1=%d SSE4.2=%d AVX=%d AVX2=%d FMA=%d "
      "AVX-512F=%d OS-AVX=%d\n",
      g_has_sse, g_has_sse2, g_has_sse3, g_has_sse41, g_has_sse42, g_has_avx,
      g_has_avx2, g_has_fma, g_has_avx512_f, g_os_avx);
  g_math_path = ParseMathPath(math_str);
  g_math_active = ResolvePath(g_math_path);
  g_math_compare_active = g_math_compare;
  g_math_ok = BytesMatch(kAddrSlerp, kSigSlerp, sizeof(kSigSlerp));
  if (!g_math_ok) {
    g_math_active = kMathX87;
    Log(g_log,
        "# math path disabled: bytes at 0x4F2240 differ - slerp not hooked\n");
  }
  Log(g_log,
      "# math path available: x87=1 Exact=1 SSE2=%d AVX=%d; requested %s, "
      "running %s\n",
      PathAvailable(kMathSse2), PathAvailable(kMathAvx),
      kMathNames[g_math_path], kMathNames[g_math_active]);

  // v1.9: keyframe search call sites (all three or none)
  g_key_ok = BytesMatch(kAddrKeysearch, kSigKeysearch, sizeof(kSigKeysearch));
  for (int k = 0; k < 3 && g_key_ok; k++)
    g_key_ok = KeySiteMatches(kKeySites[k]);
  Log(g_log,
      "# key search: %s; start %s; Fast = hint %s + prefetch %s; compare %s\n",
      g_key_ok ? "call sites redirected" : "bytes differ - not hooked",
      g_key_fast ? "FAST" : "ORIGINAL", g_key_hint ? "on" : "off",
      g_key_prefetch ? "on" : "off", g_key_compare ? "on" : "off");

  g_ms_ok = BytesMatch(kAddrMsinc, kSigMsinc, sizeof(kSigMsinc));
  g_tf_ok =
      BytesMatch(kAddrTf0, kSigTf0, 5) && BytesMatch(kAddrTf1, kSigTf1, 5);
  g_loose_ok = BytesMatch(kAddrLoose, kSigLoose, sizeof(kSigLoose));
  g_scenes_ok =
      g_loose_ok && BytesMatch(kAddrScenes, kSigScenes, sizeof(kSigScenes));
  g_new_ok = true;
  for (int k = 0; k < 3; k++)
    if (!BytesMatch(kNewSites[k], kNewSigs[k], 5)) g_new_ok = false;
  Log(g_log, "# new-node recorder: %s; PartialCreate %d (%s)\n",
      g_new_ok ? "on" : "bytes differ - off (creations stay full frames)",
      g_partial_create,
      g_partial_create == 2   ? "ON"
      : g_partial_create == 1 ? "SHADOW"
                              : "OFF");
  g_pres_ok = g_frame_timing &&
              BytesMatch(kAddrPresent, kSigPresent, sizeof(kSigPresent));
  {
    BYTE call_sig[5];
    call_sig[0] = 0xE8;
    *(DWORD*)(call_sig + 1) = kAddrCollide - (kSiteCollideCall + 5);
    g_col_ok =
        g_collide_measure && BytesMatch(kSiteCollideCall, call_sig, 5) &&
        BytesMatch(kAddrCollide, kSigCollide, sizeof(kSigCollide)) &&
        BytesMatch(
            kAddrPairStart, kSigPairstart,
            sizeof(kSigPairstart))  // v1.14 (1.13's 0x45E9D0 counter removed)
        && BytesMatch(kAddrGenPass, kSigGenpass, sizeof(kSigGenpass));
    int nd = g_d3dx_count ? PrepareD3DXCounters() : 0;
    Log(g_log, "# collision pass 0x45DC90: %s; D3DX import counters: %d\n",
        !g_collide_measure ? "off (ini)"
        : g_col_ok ? "timed; shadow pair filter on every ColShadowEvery-th call"
                   : "bytes differ - off",
        nd);
  }
  {
    char cores[300];
    ReadCoreClasses(cores, sizeof(cores));
    Log(g_log, "# frame timing: %s; CPU: %s\n",
        !g_frame_timing ? "off (ini)"
        : g_pres_ok     ? "Present wrapper 0x4DA500 timed"
                        : "bytes at 0x4DA500 differ - off",
        cores);
    LogModules(g_log);
    WriteExportMap();
  }
  g_xin_ok = XinCheck();
  Log(g_log,
      "# controller check (XInputGetState via 0x532304): %s; start %s, retry "
      "%d ms\n",
      g_xin_ok ? "hooked" : "off", kXInputModeNames[g_xin_mode],
      g_xin_retry_ms);
  Log(g_log, "# scene-list loops: %s\n",
      g_scenes_ok ? "replaced" : "bytes differ - not hooked");
  Log(g_log, "# loose-list loop: %s; start %s\n",
      g_loose_ok ? "replaced" : "bytes differ - not hooked",
      g_loose_skip ? "SKIP" : "WALK");
  Log(g_log, "# transform pass timing: %s\n",
      g_tf_ok ? "on" : "bytes differ - off");
  Log(g_log, "# ms event loop: %s; start %s\n",
      g_ms_ok ? "increment hooked" : "bytes differ - not hooked",
      g_ms_fast ? "FAST" : "ORIGINAL");

  // v1.6: change hooks, all-or-nothing (a partial set would report false
  // "unexplained" changes)
  g_chg_ok = g_census != 0;
  for (int i = 0; i < kNumChg && g_chg_ok; i++)
    if (!BytesMatch(kChgHooks[i].addr, kChgHooks[i].sig,
                    sizeof(kChgHooks[i].sig))) {
      Log(g_log,
          "# census disabled: bytes at %08lX (%s) differ - no change hooks "
          "installed\n",
          kChgHooks[i].addr, kChgHooks[i].name);
      g_chg_ok = false;
    }
  for (int i = 0; i < kNumChg && g_chg_ok; i++) {
    g_chg_tramp[i] =
        kChgHooks[i].addr == 0x0048A890
            ? MakeTramp48A890()
            : MakeTrampoline(kChgHooks[i].addr, kChgHooks[i].steal);
    if (!g_chg_tramp[i]) {
      Log(g_log, "# census disabled: no trampoline memory\n");
      g_chg_ok = false;
    }
  }
  if (g_chg_ok) {
    g_actual.reserve(65536);
    g_cache.reserve(65536);
  }

  // v1.7.2: writer trace (vectored handler + helper thread); nothing is armed
  // until needed
  if (g_writer_trace && g_chg_ok) {
    g_veh = AddVectoredExceptionHandler(1, WriterVeh);
    g_dbg_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    HANDLE th = (g_veh && g_dbg_event)
                    ? CreateThread(NULL, 0, DbgThread, NULL, 0, NULL)
                    : NULL;
    if (th)
      CloseHandle(th);
    else {
      g_writer_trace = 0;
      Log(g_log, "# writer trace unavailable\n");
    }
  } else
    g_writer_trace = 0;

  // v1.8: sampling profiler
  if (g_profile) {
    GetPrivateProfileStringA("X3Perf", "ProfileFile", "X3Perf-profile.log",
                             name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_prof_log = _fsopen(path, "a", _SH_DENYWR);
    if (g_prof_log) {
      fprintf(g_prof_log,
              "# X3Perf 1.19.3 profile session %04d-%02d-%02d %02d:%02d:%02d; "
              "columns: table,address,samples_all,samples_in_walk\n",
              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
      HANDLE ph = CreateThread(NULL, 0, ProfThread, NULL, 0, NULL);
      if (ph)
        CloseHandle(ph);
      else
        g_profile = 0;
    } else
      g_profile = 0;
  }

  // v1.5: speech thread (falls back to beeps if speech is unavailable)
  if (g_voice) {
    InitializeCriticalSection(&g_speech_cs);
    g_speech_event = CreateEventA(NULL, FALSE, FALSE, NULL);
    HANDLE th = g_speech_event
                    ? CreateThread(NULL, 0, SpeechThread, NULL, 0, NULL)
                    : NULL;
    if (th)
      CloseHandle(th);
    else
      g_speech_state = -1;
  }

  QueryPerformanceFrequency(&g_qpf);
  {  // v1.3.1: calibrate the CPU timestamp counter against QPC (~200 ms)
    LARGE_INTEGER q0, q1;
    QueryPerformanceCounter(&q0);
    unsigned __int64 c0 = __rdtsc();
    Sleep(200);
    unsigned __int64 c1 = __rdtsc();
    QueryPerformanceCounter(&q1);
    double ms =
        (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)g_qpf.QuadPart;
    g_tsc_per_ms = ms > 0 ? (double)(c1 - c0) / ms : 0;
    Log(g_log, "# TSC calibration: %.0f ticks per ms\n", g_tsc_per_ms);
  }
  g_dry.reserve(65536);
  g_live.reserve(65536);
  g_tramp_driver = MakeTrampoline(kAddrDriver, kStealDriver);
  g_tramp_visit = MakeTrampoline(kAddrVisit, kStealVisit);
  if (!g_tramp_driver || !g_tramp_visit) {
    Log(g_log, "# ABORT: could not allocate trampolines\n");
    return 0;
  }
  DWORD slerp_tramp = 0;
  if (g_math_ok) {
    slerp_tramp = MakeTrampoline(kAddrSlerp, kStealSlerp);
    if (!slerp_tramp) {
      g_math_ok = false;
      g_math_active = kMathX87;
      Log(g_log, "# math path disabled: no trampoline\n");
    }
  }

  if (g_pres_ok) {
    g_tramp_present = MakeTrampoline(
        kAddrPresent, 5);  // mov eax,[0x604C34]: absolute, safe to copy
    if (!g_tramp_present) {
      g_pres_ok = false;
      Log(g_log, "# frame timing off: no trampoline\n");
    }
  }

  bool suspended = false;
  for (int tries = 0; tries < 200 && !suspended; tries++) {
    suspended = SuspendOthersSafely();
    if (!suspended) Sleep(5);
  }
  if (!suspended) {
    Log(g_log, "# ABORT: could not find a safe moment to patch\n");
    return 0;
  }

  g_start_tick = g_window_start = GetTickCount64();
  g_col_last_log = g_start_tick;
  g_last_hook_dump = g_start_tick;
  bool ok = WriteJump(kAddrDriver, kStealDriver, (DWORD)&Hook_Driver);
  if (ok)
    ok = WriteJump(kAddrVisit, kStealVisit,
                   (DWORD)&Hook_Visit);  // v1.2: always (needed by every mode)
  if (ok && g_math_ok) {
    g_tramp_slerp = slerp_tramp;
    ok = WriteJump(kAddrSlerp, kStealSlerp, (DWORD)&Hook_Slerp);
  }
  for (int i = 0; ok && g_chg_ok && i < kNumChg; i++)
    ok = WriteJump(kChgHooks[i].addr, kChgHooks[i].steal,
                   (DWORD)kChgHooks[i].stub);
  for (int k = 0; ok && g_key_ok && k < 3; k++)
    ok = WriteCall(kKeySites[k], (DWORD)kKeyStubs[k]);
  if (ok && g_ms_ok)
    ok = WriteJump(kAddrMsinc, kStealMsinc, (DWORD)&Hook_MsInc);
  if (ok && g_tf_ok)
    ok = WriteJump(kAddrTf1, 5, (DWORD)&Hook_Tf1);  // v1.9.5 (end first)
  if (ok && g_tf_ok) ok = WriteJump(kAddrTf0, 5, (DWORD)&Hook_Tf0);
  if (ok && g_loose_ok) {
    ok = WriteJump(kAddrLoose + 2, 7,
                   (DWORD)&Hook_Loose);  // 0x48FE07: jmp ours + 2 nop
    if (ok) {
      static const BYTE short_jmp[2] = {0xEB,
                                        0x00};  // 0x48FE05: jmp short 0x48FE07
      DWORD old;
      ok = VirtualProtect((void*)kAddrLoose, 2, PAGE_EXECUTE_READWRITE, &old) !=
           0;
      if (ok) {
        memcpy((void*)kAddrLoose, short_jmp, 2);
        VirtualProtect((void*)kAddrLoose, 2, old, &old);
        FlushInstructionCache(GetCurrentProcess(), (void*)kAddrLoose, 2);
      }
    }
  }
  if (ok && g_scenes_ok) ok = WriteJump(kAddrScenes, 6, (DWORD)&Hook_Scenes);
  for (int k = 0; ok && g_new_ok && k < 3; k++)
    ok = WriteJump(kNewSites[k], 5, (DWORD)kNewStubs[k]);
  if (ok && g_pres_ok) ok = WriteJump(kAddrPresent, 5, (DWORD)&Hook_Present);
  if (ok && g_col_ok)
    ok = WriteJump(kAddrPairStart, 7, (DWORD)&Hook_PairStart) &&
         WriteJump(kAddrGenPass, 7, (DWORD)&Hook_GenPass) &&
         WriteCall(kSiteCollideCall, (DWORD)&Hook_Collide);
  if (ok && g_dx_n) ok = PatchD3DXSlots();
  if (ok && g_xin_ok) ok = XinPatch();
  ResumeAll();

  if (!ok) {
    Log(g_log, "# ERROR: patch write failed\n");
    return 0;
  }
  Log(g_log,
      "# hooks installed. Walk: Ctrl+Shift+F9 cycles, Ctrl+Shift+F10 "
      "ORIGINAL<->REPLACEMENT. "
      "Math: Ctrl+Shift+F11 cycles path, Ctrl+Shift+F8 toggles compare. "
      "Census: %s (needs walk REPLACEMENT)\n",
      g_chg_ok ? "on, 18 change hooks" : "off");
  Log(g_log,
      "seconds,mode,frames,walk_ms_avg,walk_ms_max,visits_avg,active_avg,"
      "compare_frames,compare_mismatched_roots,"
      "compare_skipped_roots,depth_fallbacks,pernode_work_ms_avg,traversal_ms_"
      "avg,"
      "math_path,math_compare,rotation_calls_per_frame,math_cmp_calls,math_cmp_"
      "diff_values,math_cmp_max_diff,math_cmp_diffs_over_1,"
      "census,census_frames,cache_usable_frames,rebuild_frames,resume_frames,"
      "uncovered_frames,census_skipped,"
      "cache_size_avg,active_list_avg,change_hook_calls,relevant_calls,not_"
      "relevant_calls,"
      "stack_checks,stack_mismatches,projection_frames,projection_pass_ms_avg,"
      "parent_mismatches,"
      "cached_frames,walk_ms_cached_avg,walk_ms_full_avg,cached_root_fallbacks,"
      "cached_resumes,safety_checks,safety_failures,cache_off,"
      "key_mode,key_compare,key_calls,key_no_hint_slot,key_hit_same,key_hit_"
      "next,key_miss,key_cmp_checks,key_cmp_mismatches,"
      "live_nodes,ms_loop,ms_steps,ms_skipped,tf_calls,tf_ms_avg,pf_dist,skip_"
      "mode,loose_visits,scene_visits,"
      "create_mode,new_nodes,new_active_frames,create_only_frames,shadow_ok,"
      "shadow_bad,shadow_fallback,"
      "frame_timing,presents,frame_ms_avg,frame_ms_max,present_ms_avg,present_"
      "ms_max,"
      "window_ms,main_cpu_ms,main_cpu_ms_coarse,process_cpu_ms,ecore_frames,"
      "hybrid,presents_other_thread,"
      "pend_mode,pending,pend_pruned,pend_unsafe,pend_extra_kept,"
      "collide_on,collide_calls,collide_ms_per_call,collide_ms_max_call,"
      "collide_pairs_per_call,collide_objects_avg,collide_objects_max,"
      "shadow_calls,shadow_ms_per_call,shadow_pairs,pred_reject_geometry,pred_"
      "reject_flags,pred_none,pred_unknown,"
      "snap_diff,snap_unsafe,model_unsafe,generic_accepts,snap_unsafe_refresh,"
      "col_mode,skip_calls,skip_ms_per_call,pairs_skipped,pairs_handed,list_"
      "ends,resyncs,live_reads,"
      "order_loops,order_match,order_loop_start_miss,order_new_at_tail,order_"
      "new_elsewhere,order_skipped_copy,order_backwards,order_other_list,"
      "trusted_skips,fallbacks,fallback_prev,fallback_tail,hash_lookups\n");  // v1.11, v1.12, v1.13   // v1.10   // v1.9 / v1.9.2 / v1.9.4 / v1.9.5 / v1.9.7
  return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_self = h;
    DisableThreadLibraryCalls(h);
    HANDLE t = CreateThread(NULL, 0, InstallThread, NULL, 0, NULL);
    if (t) CloseHandle(t);
  }
  return TRUE;  // hooks stay until the game exits; restart the game to remove
                // them
}
