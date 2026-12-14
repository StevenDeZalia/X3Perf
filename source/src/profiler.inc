// X3Perf - src/profiler.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Sampling profiler thread and its tables (Profile=1). Not a
// standalone file: it relies on the declarations of the files included before
// it.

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
  const BYTE* p = reinterpret_cast<const BYTE*>(v);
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
          static_cast<unsigned>(idx.size()));
  for (size_t i = 0; i < idx.size() && i < static_cast<size_t>(g_prof_top);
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
    if (SuspendThread(g_main_thread) == static_cast<DWORD>(-1)) {
      g_prof_fails++;
      continue;
    }
    CONTEXT c;
    c.ContextFlags = CONTEXT_CONTROL;
    if (GetThreadContext(g_main_thread, &c)) {
      eip = c.Eip;
      __try {  // EBP chain: two return addresses
        const DWORD* fp = reinterpret_cast<const DWORD*>(c.Ebp);
        if (fp) {
          r1 = fp[1];
          const DWORD* fp2 = reinterpret_cast<const DWORD*>(fp[0]);
          if (fp2) r2 = fp2[1];
        }
      } __except (EXCEPTION_EXECUTE_HANDLER) {
        r1 = r2 = 0;
      }
      if (eip < 0x00401000 || eip >= 0x00532000) {  // v1.13: outside the game:
                                                    // which game call led here
        __try {
          const DWORD* sp = reinterpret_cast<const DWORD*>(c.Esp);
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
    if (now - last_dump >= static_cast<ULONGLONG>(g_prof_every) * 1000 &&
        g_prof_log) {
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
