// X3Perf - src/state.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Game addresses and byte signatures of the scene walk, walk
// modes, shared game-thread state, Log(). Not a standalone file: it relies on
// the declarations of the files included before it.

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

// v1.19.24: walk fallback state (logic in src/driver.inc, row columns in
// src/frame_window.inc).
constexpr int kWfbWindow = 30;
static int g_wfb = 1;         // WalkFallback: 0 off, 1 on
static int g_wfb_pct = 63;    // WalkFallbackPct
static int g_wfb_hold = 240;  // WalkFallbackHold (frames)
static int g_wfb_ab_secs;     // WalkFallbackAB (0 = no A/B)
static bool g_wfb_active;     // running the game's walk now
static int g_wfb_left;        // fallback frames left
static BYTE g_wfb_ring[kWfbWindow];
static int g_wfb_pos, g_wfb_filled, g_wfb_rebuilds;
static DWORD g_wfb_frames_win, g_wfb_entries_win;
static ULONGLONG g_wfb_tot_frames, g_wfb_tot_entries, g_wfb_tot_all;
static ULONGLONG g_wfb_ab_last;
