// X3Perf - src/frame_timing.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Live node count, frame-timing state and CPU-time helpers. Not
// a standalone file: it relies on the declarations of the files included before
// it.

// v1.9.2: engine's live scene-node count (registry [[0x60464C]+0xC], count at
// +0xC); -1 if unreadable
static long LiveNodeCount(void) {
  long r = -1;
  __try {
    DWORD mgr = *reinterpret_cast<volatile DWORD*>(0x0060464C);
    if (mgr) {
      DWORD reg = *reinterpret_cast<volatile DWORD*>(mgr + 0xC);
      if (reg)
        r = static_cast<long>(*reinterpret_cast<volatile DWORD*>(reg + 0xC));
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
  return (static_cast<ULONGLONG>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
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
