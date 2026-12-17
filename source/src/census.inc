// X3Perf - src/census.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Cache checks after full walks: SimulateCached, CensusCheck,
// DumpHooks; rebuild-reason measurement (RbTick). Not a standalone file: it
// relies on the declarations of the files included before it.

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
    if (g_resume_idx >= 0 && static_cast<DWORD>(g_resume_idx) <= L.b)
      return -1;   // already resumed: full from here
    if (!L.rel) {  // root unknown to the cache
      if (L.e > L.b)
        return static_cast<long>(L.b);  // ...but it did work: missed
      continue;
    }
    if (k >= g_croots.size() || g_croots[k].root != L.root) {
      g_sim_fallback = true;
      return -1;
    }  // root order changed
    const RootRec& C = g_croots[k++];
    DWORD lim = (g_resume_idx >= 0 && static_cast<DWORD>(g_resume_idx) < L.e)
                    ? static_cast<DWORD>(g_resume_idx)
                    : L.e;
    DWORD j = C.b;
    for (DWORD i = L.b; i < lim; i++) {
      DWORD a = g_actual[i];
      while (j < C.e && g_cache[j] != a) j++;
      if (j == C.e) return static_cast<long>(i);
      j++;
    }
    if (lim < L.e) return -1;  // resumed inside this root
  }
  if (k != g_croots.size()) g_sim_fallback = true;  // expected roots not seen
  return -1;
}

// v1.19.19: rebuild reasons (RebuildReasons=1; measurement only, nothing
// changes in the walk). Every cache rebuild frame's dirty hooks are folded
// into reason groups; once per second X3Perf-rebuild.log gets the rebuild
// frames, their walk time, the frames per group (any / only that group), the
// relevant hook calls per group and every group combination seen.
constexpr int kRbGroups = 9;
constexpr int kRbCombos = 1 << kRbGroups;
static const char* const kRbGroupNames[kRbGroups] = {
    "anim",   "keyframe", "create", "attach", "destroy",
    "always", "sort",     "forced", "invalid"};
// Group of each change hook (kChgHooks order): StartAnimA/B, StopAnim = anim;
// KeyframeEvent = keyframe; NodeCreateA/B/Ext = create; NodeClone,
// ObjectDestroy, SetLinkDirect = always; AttachToObjA, AttachToParent,
// AttachToObjB, DetachFromObj, DetachToLoose = attach; NodeDestroy(Ext) =
// destroy; ListSort = sort.
static const BYTE kRbGroupOf[kNumChg] = {0, 0, 0, 1, 2, 2, 2, 5, 3,
                                         3, 3, 3, 3, 4, 4, 5, 5, 6};
static int g_rb_measure;  // 0 off (built-in default), 1 on
static FILE* g_rb_log;
static int g_rb_frame_groups = -1;  // this frame's groups (-1: not a rebuild)
static DWORD g_rb_frames_win, g_rb_census_win;
static double g_rb_ms_win;
static DWORD g_rb_any_win[kRbGroups], g_rb_only_win[kRbGroups];
static DWORD g_rb_combo_win[kRbCombos];
static ULONGLONG g_rb_rel_base[kRbGroups];
static ULONGLONG g_rb_tot_frames, g_rb_tot_any[kRbGroups],
    g_rb_tot_only[kRbGroups];
static ULONGLONG g_rb_last_log;

// Folds a frame's dirty mask (hook bits, creation shadow bit, forced bit) and
// the cache state into reason groups.
static DWORD RbGroups(DWORD dirty_mask) {
  DWORD g = 0;
  for (int k = 0; k < kNumChg; k++)
    if (dirty_mask & (1u << k)) g |= 1u << kRbGroupOf[k];
  if (dirty_mask & kShadowBit) g |= 1u << 2;
  if (dirty_mask & 0x80000000u) g |= 1u << 7;
  if (!g_cache_valid) g |= 1u << 8;
  return g;
}

// After the frame's walk time is known (Hook_Driver): counts this frame.
static void RbRecordFrame(double ms) {
  if (!g_rb_measure) return;
  if (!g_frame_cached) g_rb_census_win++;  // every full-walk frame
  if (g_rb_frame_groups < 0) return;
  DWORD g = static_cast<DWORD>(g_rb_frame_groups);
  g_rb_frame_groups = -1;
  g_rb_frames_win++;
  g_rb_tot_frames++;
  g_rb_ms_win += ms;
  g_rb_combo_win[g & (kRbCombos - 1)]++;
  for (int k = 0; k < kRbGroups; k++)
    if (g & (1u << k)) {
      g_rb_any_win[k]++;
      g_rb_tot_any[k]++;
      if (g == (1u << k)) {
        g_rb_only_win[k]++;
        g_rb_tot_only[k]++;
      }
    }
}

// Once per second on the game thread (from FlushWindow): one row in
// X3Perf-rebuild.log; every 60 s the session totals in X3Perf.log.
static void RbTick(ULONGLONG now, double objects_avg) {
  if (!g_rb_measure) return;
  ULONGLONG rel[kRbGroups] = {0};
  for (int i = 0; i < kNumChg; i++) rel[kRbGroupOf[i]] += g_chg_relevant[i];
  if (g_rb_log) {
    fprintf(g_rb_log, "%.1f,%lu,%.0f,%lu,%lu,%.3f",
            (now - g_start_tick) / 1000.0, g_frames, objects_avg,
            g_rb_census_win, g_rb_frames_win,
            g_rb_frames_win ? g_rb_ms_win / g_rb_frames_win : 0.0);
    for (int k = 0; k < kRbGroups; k++)
      fprintf(g_rb_log, ",%lu,%lu", g_rb_any_win[k], g_rb_only_win[k]);
    for (int k = 0; k < kRbGroups; k++)
      fprintf(g_rb_log, ",%I64u", rel[k] - g_rb_rel_base[k]);
    for (int c = 1; c < kRbCombos; c++)
      if (g_rb_combo_win[c]) fprintf(g_rb_log, ",%X=%lu", c, g_rb_combo_win[c]);
    fputc('\n', g_rb_log);
    fflush(g_rb_log);
  }
  for (int k = 0; k < kRbGroups; k++) {
    g_rb_rel_base[k] = rel[k];
    g_rb_any_win[k] = g_rb_only_win[k] = 0;
  }
  memset(g_rb_combo_win, 0, sizeof(g_rb_combo_win));
  g_rb_frames_win = g_rb_census_win = 0;
  g_rb_ms_win = 0;
  if (now - g_rb_last_log < 60000) return;
  g_rb_last_log = now;
  char line[600];
  int n = _snprintf_s(line, sizeof(line), _TRUNCATE, "rebuild frames %I64u;",
                      g_rb_tot_frames);
  for (int k = 0; k < kRbGroups && n >= 0; k++) {
    int m = _snprintf_s(line + n, sizeof(line) - n, _TRUNCATE,
                        " %s %I64u (only %I64u)", kRbGroupNames[k],
                        g_rb_tot_any[k], g_rb_tot_only[k]);
    n = m < 0 ? -1 : n + m;  // -1: truncated (the line keeps what fitted)
  }
  Log(g_log, "# Rebuild reasons at %.1f s: %s\n", (now - g_start_tick) / 1000.0,
      line);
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
              g_frame_no, si, static_cast<unsigned>(g_actual.size()), nd,
              GameDword(nd + 0x258), GameDword(nd + 0x1F4),
              GameDword(nd + 0x18));
        }
      }
    }
    for (int k = 0; k < kNumChg; k++)
      if (dirty_mask & (1u << k)) g_chg_dirty_frames[k]++;
    if (g_rb_measure)
      g_rb_frame_groups = static_cast<int>(RbGroups(dirty_mask));  // v1.19.19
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
        pos = static_cast<long>(k);
        break;
      }
    char names[400];
    HookNames(called_mask, names, sizeof(names));
    Log(g_cache_log,
        "UNCOVERED frame %lu%s: did-work #%ld of %u not covered by cache (%u): "
        "node %08lX link %08lX flags %08lX parent %08lX owner %08lX, in cache "
        "at %ld (%s); hooks called since last walk: %s\n",
        g_frame_no, safety ? " (safety check)" : "", i,
        static_cast<unsigned>(g_actual.size()), static_cast<unsigned>(n), nd,
        GameDword(nd + 0x258), GameDword(nd + 0x1F4), GameDword(nd + 0x18),
        GameDword(nd + 0x1C), pos, pos < 0 ? "missing" : "out of order", names);
    for (long k = i - 3; k <= i + 3; k++)
      if (k >= 0 && k < static_cast<long>(g_actual.size()))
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
      g_tot_parent_mismatches, g_rel_overflows,
      static_cast<unsigned>(g_pend_list.size()));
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
