// X3Perf - src/shots.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Shot counter (collision list 0). Not a standalone file: it
// relies on the declarations of the files included before it.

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
      g_sh_type[n] = *reinterpret_cast<volatile WORD*>(node + 0x48);
      g_sh_sub[n] = *reinterpret_cast<volatile WORD*>(node + 0x4A);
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
  DWORD key = (static_cast<DWORD>(t) << 16) | s;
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
    double cost_ms = g_tsc_per_ms > 0
                         ? static_cast<double>(g_sh_ticks_s) / g_tsc_per_ms /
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
      static_cast<double>(now - g_start_tick) - g_sh_last_non_empty >= 5000.0) {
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
