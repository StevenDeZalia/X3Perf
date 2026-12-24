// X3Perf - src/install.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Setup: settings, logs, signature checks, patching
// (InstallThread) and DllMain. Not a standalone file: it relies on the
// declarations of the files included before it.

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
static void PathNextToDll(char* out, size_t n, const char* name) {
  if (strchr(name, ':') || name[0] == '\\') {
    strncpy_s(out, n, name, _TRUNCATE);
    return;
  }
  GetModuleFileNameA(g_self, out, static_cast<DWORD>(n));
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
  g_d3dx_prof = GetPrivateProfileIntA("X3Perf", "D3DXProfile", 0,
                                      ini);  // v1.19.9 (measurement only)
  g_d3dx_cache = GetPrivateProfileIntA("X3Perf", "D3DXCache", 0,
                                       ini);  // v1.19.10
  g_d3dx_preshadow = GetPrivateProfileIntA("X3Perf", "D3DXPreShadow", 0,
                                           ini);  // v1.19.13
  // v1.19.14; built-in default on since v1.19.15 (overnight-1.19.14: 0
  // differences in 2.4 million checks, battle frame -1.9%).
  g_d3dx_preskip = GetPrivateProfileIntA("X3Perf", "D3DXPreSkip", 1, ini);
  if (g_d3dx_preskip < 0 || g_d3dx_preskip > 2) g_d3dx_preskip = 0;
  g_d3dx_preskip_ab = GetPrivateProfileIntA("X3Perf", "D3DXPreSkipAB", 0,
                                            ini);  // v1.19.14
  g_sysinfo =
      GetPrivateProfileIntA("X3Perf", "SystemInfo", 1, ini) != 0;  // v1.19.20
  if (g_d3dx_cache < 0 || g_d3dx_cache > 2) g_d3dx_cache = 0;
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
  g_wfb =
      GetPrivateProfileIntA("X3Perf", "WalkFallback", 1, ini) != 0;  // v1.19.24
  g_wfb_pct = GetPrivateProfileIntA("X3Perf", "WalkFallbackPct", 63, ini);
  if (g_wfb_pct < 1 || g_wfb_pct > 100) g_wfb_pct = 63;
  g_wfb_hold = GetPrivateProfileIntA("X3Perf", "WalkFallbackHold", 240, ini);
  if (g_wfb_hold < 1) g_wfb_hold = 240;
  g_wfb_ab_secs = GetPrivateProfileIntA("X3Perf", "WalkFallbackAB", 0, ini);
  if (g_wfb_ab_secs < 0) g_wfb_ab_secs = 0;
  g_ps =
      GetPrivateProfileIntA("X3Perf", "PatchShadow", 0, ini) != 0;  // v1.19.25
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
  g_shot_on = GetPrivateProfileIntA("X3Perf", "ShotCount", 0, ini) != 0;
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
  if (g_d3dx_prof) {
    GetPrivateProfileStringA("X3Perf", "D3DXProfileFile", "X3Perf-d3dx.log",
                             name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_dxp_log = _fsopen(path, "a", _SH_DENYWR);
  }
  if (g_d3dx_preskip) {
    GetPrivateProfileStringA("X3Perf", "D3DXPreSkipFile", "X3Perf-preskip.log",
                             name, sizeof(name), ini);
    PathNextToDll(path, sizeof(path), name);
    g_dxk_log = _fsopen(path, "a", _SH_DENYWR);
  }

  SYSTEMTIME st;
  GetLocalTime(&st);
  Log(g_log,
      "# X3Perf 1.19.31 session %04d-%02d-%02d %02d:%02d:%02d, Mode=%s, "
      "AllowReplacement=%d, MathPath=%s, MathCompare=%d, Voice=%d, Census=%d, "
      "ProjectEvery=%d\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
      kModeNames[g_mode], g_allow_replacement, math_str, g_math_compare,
      g_voice, g_census, g_project_every);
  Log(g_cmp_log,
      "# X3Perf 1.19.31 compare session %04d-%02d-%02d %02d:%02d:%02d\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_cache_log,
      "# X3Perf 1.19.31 cache session %04d-%02d-%02d %02d:%02d:%02d\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_col_log,
      "# X3Perf 1.19.31 collide session %04d-%02d-%02d %02d:%02d:%02d; lines: "
      "seconds,lists_max,<objects in each of the 32 lists, max per 10 s> and "
      "seconds,d3dx_calls_per_s,name=calls/s\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_shot_log,
      "# X3Perf 1.19.31 shots session %04d-%02d-%02d %02d:%02d:%02d (collision "
      "list 0, read once per pass)\n"
      "seconds,in_flight_max,new_per_s,ended_per_s,avg_lifetime_ms,max_"
      "lifetime_ms,own_ms_per_pass,new_by_type:subtype\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_xin_log,
      "# X3Perf 1.19.31 input session %04d-%02d-%02d %02d:%02d:%02d\n"
      "seconds,mode,calls,real_calls,cached,connected,not_connected,other_"
      "result,real_ms,real_us_max,"
      "would_cache,would_be_wrong,failed_call_wrote_state,site_4CE458,site_"
      "4D420B,site_4D5DE4,site_other,bad_index\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

  Log(g_dxp_log,
      "# X3Perf 1.19.31 d3dx session %04d-%02d-%02d %02d:%02d:%02d; rows: "
      "calls "
      "per second, ms per frame (inclusive) and repeated values of each D3DX "
      "effect method, "
      "the preshader interpreter (PreshaderVM) and CEffect::FindValueByName; "
      "every 60 s the call sites with the most time\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
  Log(g_dxk_log,
      "# X3Perf 1.19.31 preskip session %04d-%02d-%02d %02d:%02d:%02d; "
      "D3DXPreSkip=%d, D3DXPreSkipAB=%d s\n"
      "seconds,frames,objects_avg,skip_on,evals,unchanged,skipped,checked,"
      "check_diff,eval_ms_per_frame\n",
      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
      g_d3dx_preskip, g_d3dx_preskip_ab);

  if (reinterpret_cast<DWORD>(GetModuleHandleA(NULL)) != 0x00400000) {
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
  Log(g_log,
      "# game: X3TC.exe at 0x400000, Steam 3.4 signatures matched\n");  // v1.19.20
  SysInfoWrite();  // v1.19.20: system summary (SystemInfo)
  Log(g_log,
      "# walk fallback (v1.19.24): %s; the game's own walk for %d frames when "
      "at least %d%% of the last %d CACHED frames rebuilt; A/B every %d s\n",
      g_wfb ? "on" : "off", g_wfb_hold, g_wfb_pct, kWfbWindow, g_wfb_ab_secs);
  Log(g_log,
      "# patch shadow (v1.19.25): %s; measurement only: on each rebuild frame "
      "the roots touched by recorded changes are re-walked without running "
      "anything and compared with the full walk (ROADMAP R-6 step 2); "
      "v1.19.26: root order and membership also taken from the root lists "
      "(step 2a); v1.19.29: the same order also without reading the lists, "
      "from the cached order and the touched roots' links (step 2b, shadow); "
      "v1.19.30: roots that did work but were neither touched nor cached "
      "(PATCH-MISSING) and the full walk's time by kind of root (pw_); "
      "v1.19.31: the cache a live patched frame would leave, its relevant "
      "set and their checks (pc_; PATCH-KEEP, PATCH-REL, PATCH-WATCH)\n",
      g_ps ? "on" : "off");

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
    *reinterpret_cast<DWORD*>(call_sig + 1) =
        kAddrCollide - (kSiteCollideCall + 5);
    g_col_ok =
        g_collide_measure && BytesMatch(kSiteCollideCall, call_sig, 5) &&
        BytesMatch(kAddrCollide, kSigCollide, sizeof(kSigCollide)) &&
        BytesMatch(
            kAddrPairStart, kSigPairstart,
            sizeof(kSigPairstart))  // v1.14 (1.13's 0x45E9D0 counter removed)
        && BytesMatch(kAddrGenPass, kSigGenpass, sizeof(kSigGenpass));
    int nd = g_d3dx_count ? PrepareD3DXCounters() : 0;
    g_dxp_ok = g_d3dx_prof && DxProfPrepare();
    Log(g_log, "# D3DX profile (v1.19.9): %s\n",
        !g_d3dx_prof ? "off (ini)"
        : g_dxp_ok   ? "on: 23 effect methods, preshader interpreter, "
                       "FindValueByName, EvaluatePreShader (X3Perf-d3dx.log)"
                     : "off (see reason above)");
    g_dxk_ok =
        (g_dxp_ok || g_d3dx_preskip || g_d3dx_preshadow) && DxPreSkipPrepare();
    Log(g_log, "# D3DX preshader skip (v1.19.16): %s; A/B every %d s\n",
        !g_d3dx_preskip       ? "off (ini)"
        : !g_dxk_ok           ? "off (see reason above)"
        : g_d3dx_preskip == 2 ? "on, every skippable run checked (test mode)"
                              : "on, every 64th skippable run checked",
        g_d3dx_preskip_ab);
    Log(g_log, "# D3DX preshader shadow (v1.19.13): %s\n",
        !g_d3dx_preshadow ? "off (ini)"
        : g_dxk_ok        ? "on: outputs of unchanged-input runs compared "
                            "(every 16th changed-input run as a control)"
                          : "off (see reason above)");
    g_dxc_ok = g_d3dx_cache && DxCachePrepare();
    Log(g_log, "# D3DX cache (v1.19.11): %s\n",
        !g_d3dx_cache       ? "off (ini)"
        : !g_dxc_ok         ? "off (see reason above)"
        : g_d3dx_cache == 2 ? "on, every answer checked against D3DX"
                            : "on, every 64th answer checked against D3DX");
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
              "# X3Perf 1.19.31 profile session %04d-%02d-%02d %02d:%02d:%02d; "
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
    double ms = static_cast<double>(q1.QuadPart - q0.QuadPart) * 1000.0 /
                static_cast<double>(g_qpf.QuadPart);
    g_tsc_per_ms = ms > 0 ? static_cast<double>(c1 - c0) / ms : 0;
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
  bool ok = WriteJump(kAddrDriver, kStealDriver,
                      reinterpret_cast<DWORD>(&Hook_Driver));
  if (ok)
    ok = WriteJump(kAddrVisit, kStealVisit,
                   reinterpret_cast<DWORD>(
                       &Hook_Visit));  // v1.2: always (needed by every mode)
  if (ok && g_math_ok) {
    g_tramp_slerp = slerp_tramp;
    ok = WriteJump(kAddrSlerp, kStealSlerp,
                   reinterpret_cast<DWORD>(&Hook_Slerp));
  }
  for (int i = 0; ok && g_chg_ok && i < kNumChg; i++)
    ok = WriteJump(kChgHooks[i].addr, kChgHooks[i].steal,
                   reinterpret_cast<DWORD>(kChgHooks[i].stub));
  for (int k = 0; ok && g_key_ok && k < 3; k++)
    ok = WriteCall(kKeySites[k], reinterpret_cast<DWORD>(kKeyStubs[k]));
  if (ok && g_ms_ok)
    ok = WriteJump(kAddrMsinc, kStealMsinc,
                   reinterpret_cast<DWORD>(&Hook_MsInc));
  if (ok && g_tf_ok)
    ok = WriteJump(kAddrTf1, 5,
                   reinterpret_cast<DWORD>(&Hook_Tf1));  // v1.9.5 (end first)
  if (ok && g_tf_ok)
    ok = WriteJump(kAddrTf0, 5, reinterpret_cast<DWORD>(&Hook_Tf0));
  if (ok && g_loose_ok) {
    ok = WriteJump(
        kAddrLoose + 2, 7,
        reinterpret_cast<DWORD>(&Hook_Loose));  // 0x48FE07: jmp ours + 2 nop
    if (ok) {
      static const BYTE short_jmp[2] = {0xEB,
                                        0x00};  // 0x48FE05: jmp short 0x48FE07
      DWORD old;
      ok = VirtualProtect(reinterpret_cast<void*>(kAddrLoose), 2,
                          PAGE_EXECUTE_READWRITE, &old) != 0;
      if (ok) {
        memcpy(reinterpret_cast<void*>(kAddrLoose), short_jmp, 2);
        VirtualProtect(reinterpret_cast<void*>(kAddrLoose), 2, old, &old);
        FlushInstructionCache(GetCurrentProcess(),
                              reinterpret_cast<void*>(kAddrLoose), 2);
      }
    }
  }
  if (ok && g_scenes_ok)
    ok = WriteJump(kAddrScenes, 6, reinterpret_cast<DWORD>(&Hook_Scenes));
  for (int k = 0; ok && g_new_ok && k < 3; k++)
    ok = WriteJump(kNewSites[k], 5, reinterpret_cast<DWORD>(kNewStubs[k]));
  if (ok && g_pres_ok)
    ok = WriteJump(kAddrPresent, 5, reinterpret_cast<DWORD>(&Hook_Present));
  if (ok && g_col_ok)
    ok = WriteJump(kAddrPairStart, 7,
                   reinterpret_cast<DWORD>(&Hook_PairStart)) &&
         WriteJump(kAddrGenPass, 7, reinterpret_cast<DWORD>(&Hook_GenPass)) &&
         WriteCall(kSiteCollideCall, reinterpret_cast<DWORD>(&Hook_Collide));
  if (ok && g_dx_n) ok = PatchD3DXSlots();
  if (ok && g_dxp_ok) ok = DxProfPatch();
  if (ok && g_dxk_ok) ok = DxPreSkipPatch();  // v1.19.14
  if (ok && g_dxc_ok) ok = DxCachePatch();
  if (ok && g_xin_ok) ok = XinPatch();
  ResumeAll();

  if (!ok) {
    Log(g_log, "# ERROR: patch write failed\n");
    return 0;
  }
  if (g_dxp_ok) DxProfHeader();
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
      "trusted_skips,fallbacks,fallback_prev,fallback_tail,hash_lookups,"
      "walk_fallback,walk_fallback_frames,walk_fallback_entries,"  // v1.19.24
      "patch_shadow,ps_rebuilds,ps_compared,ps_exact,ps_skip_unlocalized,"
      "ps_skip_fell_back,ps_skip_walk_change,ps_skip_other,ps_bad_untouched,"
      "ps_bad_rewalked,ps_bad_roots,ps_bad_order,ps_touched_roots_avg,"
      "ps_visits_avg,ps_ms_avg,ps_walk_ms_avg,"  // v1.19.25
      "ps2_exact,ps2_bad_order,ps2_list0_frames,ps2_listed_roots_avg,"
      "ps2_list_ms_avg,ps2_unlisted_avg,"  // v1.19.26
      "ps3_exact,ps3_bad_order,ps3_agree,ps3_fallback,ps3_member_bad,"
      "ps3_sorted_lists,ps3_unknown_list,ps3_ms_avg,"  // v1.19.29
      "pw_frames,pw_touched_ms,pw_cached_ms,pw_other_ms,"  // v1.19.30
      "pc_frames,pc_build_ms,pw_watch_ms,pc_cover_bad,pc_keep_bad,pc_rel_bad,"
      "pc_miss_new,pc_miss_watch\n");  // v1.19.31
                                                    // //
                                                    // v1.11,
                                                    // v1.12,
                                                    // v1.13
                                                    // //
                                                    // v1.10
                                                    // // v1.9
                                                    // /
                                                    // v1.9.2
                                                    // /
                                                    // v1.9.4
                                                    // /
                                                    // v1.9.5
                                                    // /
                                                    // v1.9.7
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
