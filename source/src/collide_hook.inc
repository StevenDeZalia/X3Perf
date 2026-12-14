// X3Perf - src/collide_hook.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Hook_Collide: the per-frame entry to the collision pass
// (shadow / skip / plain, shot counter, timing). Not a standalone file: it
// relies on the declarations of the files included before it.

// Replaces the call at 0x43AF6F to the collision pass 0x45DC90 (__stdcall, obj
// = the pass's owner; lists at [obj+0x50]). Decides per pass: shadow (every
// 64th in ColMode 2), skip (copy taken, trusted-order skipping during the
// game's loop) or plain; runs the shot counter; then calls the game's pass and
// times it. The game's pass always runs: skipping happens inside it.
static void __stdcall Hook_Collide(DWORD obj) {
  if (g_shot_on) {
    ShotPass(obj, static_cast<double>(GetTickCount64() - g_start_tick));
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
             (g_col_call_no % static_cast<DWORD>(g_col_shadow_every)) == 1;
  else if (g_col_mode == 2) {
    shadow = (g_col_call_no % 64) == 1;
    skip = !shadow && g_col_last_objs >= static_cast<DWORD>(g_col_skip_min);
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
    for (int c = 0; c < 32; c++) t += static_cast<DWORD>(g_arr[c].size());
    g_col_last_objs = t;
  }
  LARGE_INTEGER t0, t1;
  QueryPerformanceCounter(&t0);
  (reinterpret_cast<CollideFn>(kAddrCollide))(obj);
  QueryPerformanceCounter(&t1);
  g_col_shadow_on = 0;
  g_cur_pred_reject = 0;
  g_col_skip_on = 0;
  double ms = static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 /
              static_cast<double>(g_qpf.QuadPart);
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
