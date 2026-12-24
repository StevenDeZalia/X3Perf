// X3Perf - src/frame_window.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Present timing, P- / E-core detection and the once-a-second
// log row (FlushWindow). Not a standalone file: it relies on the declarations
// of the files included before it.

// Wraps the game's Present wrapper 0x4DA500 (one caller, 0x4E3817): times
// Present, the interval between frames and which core class (P / E) the game
// thread is on. The game's call is unchanged.
static void __cdecl Hook_Present(void) {
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  (reinterpret_cast<PresentFn>(g_tramp_present))();
  QueryPerformanceCounter(&t1);
  if (GetCurrentThreadId() != g_main_tid) {
    g_pres_other++;
    return;
  }
  double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 /
              static_cast<double>(g_qpf.QuadPart);
  g_pres_win++;
  g_tot_presents++;
  g_pres_ms_sum += ms;
  if (ms > g_pres_ms_max) g_pres_ms_max = ms;
  if (g_last_present_qpc) {
    double f = static_cast<double>(t0.QuadPart - g_last_present_qpc) * 1000.0 /
               static_cast<double>(g_qpf.QuadPart);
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
          reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(&buf[0]),
          &len)) {
    strncpy_s(desc, n, "unavailable", _TRUNCATE);
    return;
  }
  BYTE min_c = 255, max_c = 0;
  int cores = 0;
  for (DWORD off = 0; off < len;) {
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX e =
        reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(&buf[off]);
    if (!e->Size) break;
    if (e->Relationship == RelationProcessorCore) {
      BYTE cls = (reinterpret_cast<BYTE*>(
          &e->Processor))[1];  // PROCESSOR_RELATIONSHIP.EfficiencyClass
                               // (byte 1)
      cores++;
      if (cls < min_c) min_c = cls;
      if (cls > max_c) max_c = cls;
      for (WORD g = 0; g < e->Processor.GroupCount; g++) {
        if (e->Processor.GroupMask[g].Group != 0) continue;
        KAFFINITY m = e->Processor.GroupMask[g].Mask;
        for (int b = 0; b < 32; b++)
          if (m & (static_cast<KAFFINITY>(1) << b)) g_cpu_class[b] = cls;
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
    if (GetActiveProcessorCount(0) > static_cast<DWORD>(b))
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

// v1.19.30: ms per timed rebuild frame for the pw_ columns.
static double PwMs(ULONGLONG ticks) {
  return (g_pw_frames_win && g_tsc_per_ms > 0)
             ? static_cast<double>(ticks) / g_tsc_per_ms / g_pw_frames_win
             : 0.0;
}

// Once per second on the game thread: writes the X3Perf.log row (frame, walk,
// cache, collision, controller, safety counters), the 10 s collide-log line and
// the shot-counter line, then resets the per-second counters.
static void SysPowerTick(ULONGLONG now);  // v1.19.20: src/sysinfo.inc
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
    ft_win = static_cast<double>(q.QuadPart - g_win_qpc.QuadPart) * 1000.0 /
             static_cast<double>(g_qpf.QuadPart);
    ft_cyc = g_tsc_per_ms > 0 && cyc
                 ? static_cast<double>(cyc - g_win_cycles) / g_tsc_per_ms
                 : -1;
    ft_thr = thr ? static_cast<double>(thr - g_win_thread100ns) / 10000.0 : -1;
    ft_proc = prc ? static_cast<double>(prc - g_win_proc100ns) / 10000.0 : -1;
  }
  double secs = (now - g_start_tick) / 1000.0;
  double self_ms = g_tsc_per_ms > 0 ? static_cast<double>(g_self_ticks_sum) /
                                          g_tsc_per_ms / g_frames
                                    : 0;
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
      "%lu,%lu,%lu,%lu,%lu,"
      "%d,%lu,%lu,"  // v1.19.24: walk fallback
      "%d,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%.1f,%.0f,%.3f,%.3f,"
      "%lu,%lu,%lu,%.0f,%.3f,%.2f,"
      "%lu,%lu,%lu,%lu,%lu,%.0f,%.0f,%.3f,"  // v1.19.29
      "%lu,%.3f,%.3f,%.3f,"  // v1.19.30
      "%lu,%.3f,%.3f,%lu,%lu,%lu,%lu,%lu\n",  // v1.19.31
      secs, kModeNames[g_frame_mode], g_frames, g_ms_sum / g_frames, g_ms_max,
      static_cast<double>(g_visits_sum) / g_frames,
      static_cast<double>(g_active_sum) / g_frames, g_cmp_frames,
      g_cmp_mismatch_frames, g_cmp_skipped, g_fallbacks, self_ms,
      g_frame_mode == kModeReplacement ? g_ms_sum / g_frames - self_ms : 0.0,
      kMathNames[g_math_active], static_cast<int>(g_math_compare_active),
      g_slerp_frames ? static_cast<double>(g_slerp_sum) / g_slerp_frames : 0.0,
      g_mc_calls, g_mc_diff_values, g_mc_max_diff, g_mc_over1,
      static_cast<int>(g_census && g_chg_ok), g_cen_frames, g_cen_hits,
      g_cen_rebuilds, g_cen_resumes, g_cen_uncovered, g_cen_skipped,
      g_cen_frames ? static_cast<double>(g_cen_cache_sum) / g_cen_frames : 0.0,
      g_cen_frames ? static_cast<double>(g_cen_actual_sum) / g_cen_frames : 0.0,
      chg_total - g_chg_window_base, rel_tot - g_rel_window_base,
      irr_tot - g_irr_window_base, g_cen_stack_checks, g_cen_stack_mismatches,
      g_proj_frames,
      (g_proj_frames && g_tsc_per_ms > 0)
          ? static_cast<double>(g_proj_ticks) / g_tsc_per_ms / g_proj_frames
          : 0.0,
      g_cen_parent_mismatches, g_cf_frames,
      g_cf_frames ? g_cf_ms_sum / g_cf_frames : 0.0,
      g_full_frames ? g_full_ms_sum / g_full_frames : 0.0, g_cf_root_fallbacks,
      g_cf_resumes, g_safety_checks, g_safety_fails,
      static_cast<int>(g_cache_broken),
      g_key_ok ? g_key_fast * (1 + 2 * g_key_hint + 4 * g_key_prefetch) : -1,
      g_key_compare,  // v1.9.1: 0 Original, 1+2 hint+4 prefetch
      g_ks_calls, g_ks_no_slot, g_ks_hit_same, g_ks_hit_next, g_ks_miss,
      g_ks_cmp, g_ks_cmp_bad, LiveNodeCount(), g_ms_ok ? g_ms_fast : -1,
      g_ms_steps, g_ms_skipped, g_tf_calls,
      (g_tf_calls && g_tsc_per_ms > 0)
          ? static_cast<double>((static_cast<ULONGLONG>(g_tf_sum_hi) << 32) |
                                g_tf_sum_lo) /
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
      static_cast<int>(g_hybrid), g_pres_other, g_pend_mode, g_pend_count_last,
      g_pend_pruned_win, g_pend_unsafe_win, g_pend_extra_win, g_col_ok ? 1 : 0,
      g_col_calls_win, g_col_calls_win ? g_col_ms_sum / g_col_calls_win : 0.0,
      g_col_ms_max,  // v1.13 (v1.14: per normal call)
      g_sp_calls_win ? static_cast<double>(g_sp_pairs_win) / g_sp_calls_win
                     : 0.0,  // v1.14: pairs per shadow call
      g_col_obj_samples ? static_cast<double>(g_col_obj_sum) / g_col_obj_samples
                        : 0.0,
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
      g_sk_hash_win,                               // v1.17, v1.17.1
      g_wfb, g_wfb_frames_win, g_wfb_entries_win,  // v1.19.24
      g_ps, g_ps_rebuild_win, g_ps_cmp_win, g_ps_exact_win, g_ps_unloc_win,
      g_ps_force_win, g_ps_walkchg_win, g_ps_other_win, g_ps_bad_keep_win,
      g_ps_bad_rewalk_win, g_ps_bad_roots_win, g_ps_bad_order_win,
      g_ps_armed_win ? static_cast<double>(g_ps_roots_win) / g_ps_armed_win
                     : 0.0,
      g_ps_armed_win ? static_cast<double>(g_ps_visits_win) / g_ps_armed_win
                     : 0.0,
      (g_ps_armed_win && g_tsc_per_ms > 0)
          ? static_cast<double>(g_ps_ticks_win) / g_tsc_per_ms / g_ps_armed_win
          : 0.0,
      g_ps_cmp_win ? g_ps_walk_ms_win / g_ps_cmp_win : 0.0,  // v1.19.25
      g_ps2_exact_win, g_ps2_order_win, g_ps2_list0_win,
      g_ps_armed_win ? static_cast<double>(g_ps_listed_win) / g_ps_armed_win
                     : 0.0,
      (g_ps_armed_win && g_tsc_per_ms > 0)
          ? static_cast<double>(g_ps_list_ticks_win) / g_tsc_per_ms /
                g_ps_armed_win
          : 0.0,
      g_ps_armed_win ? static_cast<double>(g_ps_unlisted_win) / g_ps_armed_win
                     : 0.0,  // v1.19.26
      g_ps3_exact_win, g_ps3_order_win, g_ps3_agree_win, g_ps3_fallback_win,
      g_ps3_member_bad_win, static_cast<double>(g_ps3_sorted_win),
      static_cast<double>(g_ps3_unknown_win),
      (g_ps_armed_win && g_tsc_per_ms > 0)
          ? static_cast<double>(g_ps3_ticks_win) / g_tsc_per_ms /
                g_ps_armed_win
          : 0.0,  // v1.19.29
      g_pw_frames_win, PwMs(g_pw_ticks_touched_win),
      PwMs(g_pw_ticks_cached_win), PwMs(g_pw_ticks_other_win),  // v1.19.30
      g_pc_frames_win,
      (g_pc_frames_win && g_tsc_per_ms > 0)
          ? static_cast<double>(g_pc_ticks_win) / g_tsc_per_ms / g_pc_frames_win
          : 0.0,
      PwMs(g_pw_ticks_watch_win), g_pc_cover_bad_win, g_pc_keep_bad_win,
      g_pc_rel_bad_win, g_pc_miss_new_win, g_pc_miss_watch_win);  // v1.19.31
  g_wfb_frames_win = g_wfb_entries_win = 0;
  g_ps_rebuild_win = g_ps_cmp_win = g_ps_exact_win = g_ps_unloc_win =
      g_ps_force_win = g_ps_walkchg_win = g_ps_other_win = g_ps_bad_keep_win =
          g_ps_bad_rewalk_win = g_ps_bad_roots_win = g_ps_bad_order_win =
              g_ps_armed_win = 0;
  g_ps_roots_win = g_ps_visits_win = g_ps_ticks_win = 0;
  g_ps2_exact_win = g_ps2_order_win = g_ps2_list0_win = 0;  // v1.19.26
  g_ps_listed_win = g_ps_list_ticks_win = g_ps_unlisted_win = 0;
  g_ps3_exact_win = g_ps3_order_win = g_ps3_agree_win = g_ps3_fallback_win =
      g_ps3_member_bad_win = 0;  // v1.19.29
  g_ps3_ticks_win = g_ps3_sorted_win = g_ps3_unknown_win = 0;
  g_pw_frames_win = 0;  // v1.19.30
  g_pw_ticks_touched_win = g_pw_ticks_cached_win = g_pw_ticks_other_win = 0;
  g_pw_ticks_watch_win = g_pc_ticks_win = 0;  // v1.19.31
  g_pc_frames_win = g_pc_cover_bad_win = g_pc_keep_bad_win = g_pc_rel_bad_win =
      g_pc_miss_new_win = g_pc_miss_watch_win = 0;
  g_ps_walk_ms_win = 0.0;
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
  DxCacheTick(now);  // v1.19.10
  double dx_objects =
      g_col_obj_samples ? static_cast<double>(g_col_obj_sum) / g_col_obj_samples
                        : 0.0;
  DxPreSkipTick(now, dx_objects);  // v1.19.14 (v1.19.13 shadow totals)
  DxProfTick(now, dx_objects);     // v1.19.9
  g_col_calls_win = g_col_pairs_win = g_col_obj_samples = g_col_obj_sum =
      g_col_obj_max = 0;
  g_col_ms_sum = g_col_ms_max = 0;
  ColLogTick(now);
  ShotTick(now);
  SysPowerTick(now);  // v1.19.20: power source / plan / mode changes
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
