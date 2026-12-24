// X3Perf - src/driver.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Hotkeys and the per-frame driver hook (Hook_Driver). Not a
// standalone file: it relies on the declarations of the files included before
// it.

// v1.19.24: walk fallback (ROADMAP R-6 step 1b). In battle most frames
// rebuild the cache (a full walk plus census, ~6.7-7 ms), which costs more than
// the game's own walk (~5.3 ms): overnight-1.19.23 measured X3Perf's walk
// slower than the game's above ~950 objects. While at least WalkFallbackPct %
// of the last kWfbWindow CACHED frames were rebuilds, the next WalkFallbackHold
// frames run the game's own walk (mode ORIGINAL in the log rows); then the
// cache is tried again (its first frame is a rebuild). Break-even: with a
// cached frame ~2.45 ms, a rebuild ~6.8 ms and the game's walk ~5.2 ms, the
// cache only wins while under ~63% of frames rebuild. WalkFallbackAB=N
// switches the fallback on and off every N s for a matched A/B.
// (state: src/state.inc)
static void WfbReset(void) {
  memset(g_wfb_ring, 0, sizeof(g_wfb_ring));
  g_wfb_pos = g_wfb_filled = g_wfb_rebuilds = 0;
}
// After each CACHED-mode frame (not a fallback frame): records whether it
// rebuilt and starts a fallback when rebuilds dominate.
static void WfbNote(bool rebuilt) {
  if (!g_wfb) return;
  g_wfb_rebuilds += (rebuilt ? 1 : 0) - g_wfb_ring[g_wfb_pos];
  g_wfb_ring[g_wfb_pos] = rebuilt ? 1 : 0;
  g_wfb_pos = (g_wfb_pos + 1) % kWfbWindow;
  if (g_wfb_filled < kWfbWindow) g_wfb_filled++;
  if (g_wfb_filled == kWfbWindow &&
      g_wfb_rebuilds * 100 >= g_wfb_pct * kWfbWindow) {
    g_wfb_active = true;
    g_wfb_left = g_wfb_hold;
    g_wfb_entries_win++;
    g_wfb_tot_entries++;
    WfbReset();
  }
}
static void WfbAbTick(ULONGLONG now) {
  if (g_wfb_ab_secs <= 0) return;
  if (!g_wfb_ab_last) {
    g_wfb_ab_last = now;
    return;
  }
  if (now - g_wfb_ab_last < static_cast<ULONGLONG>(g_wfb_ab_secs) * 1000)
    return;
  g_wfb_ab_last = now;
  FlushWindow(now);  // close the second under the old phase
  g_wfb = !g_wfb;
  g_wfb_active = false;
  WfbReset();
  Log(g_log, "# %.1f s: walk fallback %s (automatic A/B every %d s)\n",
      (now - g_start_tick) / 1000.0, g_wfb ? "ON" : "OFF", g_wfb_ab_secs);
}

static void PollHotkey(ULONGLONG now) {
  WfbAbTick(now);  // v1.19.24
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
      if (now - last_ab >= static_cast<ULONGLONG>(g_col_ab_secs) * 1000) {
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
        "X 3 Perf 1 point 19 point 31 ready. Walk: %s. %s.%s%s%s%s%s%s%s%s%s%s",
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
  // v1.19.24: during a walk fallback, a CACHED session runs this frame as
  // ORIGINAL (the game's own walk; the cache is invalidated as usual).
  int want_mode = g_mode;
  if (want_mode == kModeCached && g_wfb && g_wfb_active) {
    want_mode = kModeOriginal;
    if (--g_wfb_left <= 0) g_wfb_active = false;  // next frame tries the cache
    g_wfb_frames_win++;
    g_wfb_tot_frames++;
  }
  if (want_mode != g_frame_mode) {
    FlushWindow(now);
    g_frame_mode = want_mode;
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
    if (g_ps) {  // v1.19.25: patch shadow: active new nodes are changes
      if (over) g_ps_over = 1;
      PsRecordNew(g_new_nodes, c);
    }
    if (c > 0 || over) {
      g_new_win += static_cast<DWORD>(c);
      g_tot_new += static_cast<ULONGLONG>(c);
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
  if (g_mode == kModeCached) g_wfb_tot_all++;  // v1.19.24: frames counted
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
  g_pend_count_last = static_cast<DWORD>(g_pend_list.size());
  bool proj = false;
  if (g_diag_on && g_cache_valid && !dirty_mask && g_project_every > 0 &&
      (g_frame_no % g_project_every) == 0) {
    ProjectPass();  // before the walk, so memory is as cold as the walk sees it
    proj = true;  // this frame's walk is not timed (the pass warmed the cache)
  }
  // v1.19.25: patch shadow: take this frame's change records; on a rebuild
  // frame with a valid cache, predict the touched roots (before the walk
  // timer).
  g_ps_compared = false;
  if (g_ps)
    PsBegin(g_census_on && g_cache_valid && g_rel_valid && dirty_mask != 0,
            dirty_mask);
  ULONG before[kNumChg];
  for (int i = 0; i < kNumChg; i++) before[i] = g_chg_calls[i];

  g_visits = 0;
  g_active = 0;
  g_self_ticks = 0;  // v1.3.1: reset per-node timing
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  (reinterpret_cast<DriverFn>(
      g_tramp_driver))();  // the driver; top-level visits go through Hook_Visit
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
  if (cached_mode) WfbNote(!g_frame_cached);  // v1.19.24
  g_census_on = false;
  if (g_ps_armed) {  // v1.19.25: predicted but not compared (depth fallback)
    g_ps_other_win++;
    g_ps_tot_fault++;
    g_ps_armed = false;
  }
  g_ps_time_roots = false;  // v1.19.30: never past the frame's walk

  double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 /
              static_cast<double>(g_qpf.QuadPart);
  if (g_ps_compared) g_ps_walk_ms_win += ms;  // v1.19.25: that frame's walk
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
    Log(g_log,
        "# walk fallback at %.1f s: %s, entries %I64u, fallback frames %I64u "
        "of %I64u CACHED-session frames\n",
        (now - g_start_tick) / 1000.0, g_wfb ? "on" : "off", g_wfb_tot_entries,
        g_wfb_tot_frames, g_wfb_tot_all);     // v1.19.24
    PsTotals((now - g_start_tick) / 1000.0);  // v1.19.25
  }
}
