// X3Perf - src/patch_shadow.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). v1.19.25: patch shadow (ROADMAP R-6 step 2, measurement
// only). Not a standalone file: it relies on the declarations of the files
// included before it.
//
// Question: on a frame that rebuilds the cache, could the new cache have been
// made from the old one by re-walking only the roots that a recorded change
// touched, and how long would that take? Nothing here changes what the game
// runs.
//   - The change hooks record, for every call that marks the cache dirty, the
//     root of the node at the time of the call (PsRecord) and, where the node
//     may move, the node itself to look up again at the next frame. Destroyed
//     nodes are noted (PsRecordDead). A dirty call without a node (e.g.
//     ObjectDestroy) makes the frame "unlocalized".
//   - At the start of a rebuild frame (PsBegin, before the walk) the touched
//     roots are re-walked without calling anything (post-order, active nodes
//     only, the same order as the walker). Every other root is assumed to keep
//     its cached nodes. The time taken is measured.
//   - After the full walk, before the cache is rebuilt from it (PsCompare): the
//     prediction is compared with what actually did work, root by root, plus
//     the order of the roots and the place of new roots in their list.
// v1.19.26 (step 2a): the prediction also reads the root lists the driver walks
// (the loose list, then each scene's two lists) to put the roots in their
// current order and to drop touched roots that are in no list; roots of the
// list after the scenes (not read) keep their cached order. Compared as a
// second result: the walk's roots with work must appear in that order. The
// list read is timed separately.
// Counters per log window (X3Perf.log columns) and totals every 60 s; the
// first mismatches are described in X3Perf-cache.log.

static int g_ps;               // PatchShadow: 0 off (built-in default), 1 on
constexpr int kPsMax = 16384;  // change records per frame
constexpr int kPsDeadMax = 16384;       // destroyed nodes per frame
constexpr int kPsPredMax = 131072;      // predicted active nodes per frame
constexpr DWORD kPsVisitMax = 4000000;  // dry-walk visits per frame
static DWORD g_ps_rec_root[kPsMax];     // root at the time of the call (0 none)
static DWORD g_ps_rec_node[kPsMax];     // node to look up again (0 none)
static volatile LONG g_ps_n;
static volatile LONG g_ps_over;   // more records than kPsMax
static volatile LONG g_ps_unloc;  // a dirty change without a node
static DWORD g_ps_dead_node[kPsDeadMax];
static DWORD g_ps_dead_seq[kPsDeadMax];  // g_ps_n when it was destroyed
static volatile LONG g_ps_dead_n;

// Root of node n now: follows the parent field (+0x18) to the node whose
// parent is 0. 0 if unreadable or deeper than the walker's stack.
static DWORD PsRootOf(DWORD n) {
  __try {
    for (int d = 0; n && d < kMaxDepth; d++) {
      DWORD p = GameDword(n + 0x18);
      if (!p) return n;
      n = p;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return 0;
}

// A change hook marked the cache dirty for node n. look_later: n may be
// attached elsewhere by the game function that follows, so its root is looked
// up again at the next frame too.
static void PsRecord(DWORD n, bool look_later) {
  if (!n) {
    g_ps_unloc = 1;
    return;
  }
  LONG k = InterlockedIncrement(&g_ps_n) - 1;
  if (k >= kPsMax) {
    g_ps_over = 1;
    return;
  }
  g_ps_rec_root[k] = PsRootOf(n);
  g_ps_rec_node[k] = look_later ? n : 0;
}

// Node n is being destroyed (NodeDestroy / NodeDestroyExt). Recorded after the
// call's own PsRecord, so a later record of the same address (memory reused by
// a new node) counts as alive.
static void PsRecordDead(DWORD n) {
  LONG k = InterlockedIncrement(&g_ps_dead_n) - 1;
  if (k >= kPsDeadMax) {
    g_ps_over = 1;
    return;
  }
  g_ps_dead_node[k] = n;
  g_ps_dead_seq[k] = static_cast<DWORD>(g_ps_n);
}

// New nodes recorded since the last walk (v1.10 list), before it is cleared:
// the active ones are changes to localize. SEH: unreadable -> unlocalized.
static void PsRecordNew(const DWORD* nodes, LONG c) {
  __try {
    for (LONG k = 0; k < c; k++) {
      DWORD n = nodes[k];
      if (n && IsActive(n)) PsRecord(n, true);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_ps_unloc = 1;
  }
}

// --- prediction (frame start) ---
struct PsSeg {
  DWORD root, b, e;  // predicted nodes g_ps_pred[b, e)
};
static DWORD g_ps_pred[kPsPredMax];
static DWORD g_ps_pred_n;
static std::vector<PsSeg> g_ps_seg;  // touched roots, sorted by root
static Frame g_ps_stack[kMaxDepth];
static bool g_ps_armed;     // prediction made this frame: compare after walk
static bool g_ps_compared;  // compared this frame (driver adds walk time)
static DWORD g_ps_visits;   // dry-walk visits this frame

// Dry walk of one root in the walker's order (children first, list order, then
// the node itself), appending the active nodes to g_ps_pred. Calls nothing in
// the game. false: unreadable, too deep or over a limit.
static bool PsDryWalk(DWORD root) {
  __try {
    g_ps_stack[0].node = root;
    g_ps_stack[0].child = GameDword(root + 0x0C);
    int sp = 1;
    while (sp > 0) {
      Frame* f = &g_ps_stack[sp - 1];
      DWORD c = f->child;
      DWORD cnext = c ? GameDword(c) : 0;
      if (cnext != 0) {
        if (sp >= kMaxDepth || ++g_ps_visits > kPsVisitMax) return false;
        g_ps_stack[sp].node = c;
        g_ps_stack[sp].child = GameDword(c + 0x0C);
        sp++;
      } else {
        DWORD n = f->node;
        if (IsActive(n)) {
          if (g_ps_pred_n >= kPsPredMax) return false;
          g_ps_pred[g_ps_pred_n++] = n;
        }
        sp--;
        if (sp > 0) {
          Frame* p = &g_ps_stack[sp - 1];
          p->child = GameDword(p->child);
        }
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
  return true;
}

// --- counters (per log window, and totals) ---
static DWORD g_ps_rebuild_win, g_ps_cmp_win, g_ps_exact_win, g_ps_unloc_win,
    g_ps_force_win, g_ps_walkchg_win, g_ps_other_win, g_ps_bad_keep_win,
    g_ps_bad_rewalk_win, g_ps_bad_roots_win, g_ps_bad_order_win;
static ULONGLONG g_ps_roots_win, g_ps_visits_win, g_ps_ticks_win;
static DWORD g_ps_armed_win;
static double g_ps_walk_ms_win;
static ULONGLONG g_ps_tot_rebuild, g_ps_tot_cmp, g_ps_tot_exact, g_ps_tot_unloc,
    g_ps_tot_force, g_ps_tot_walkchg, g_ps_tot_over, g_ps_tot_fault,
    g_ps_tot_bad_keep, g_ps_tot_bad_rewalk, g_ps_tot_missing, g_ps_tot_extra,
    g_ps_tot_lost, g_ps_tot_order, g_ps_tot_newpos, g_ps_tot_newpos_unknown;
static int g_ps_details;

// --- v1.19.26: root lists (step 2a) ---
constexpr DWORD kPsListMax = 262144;
static DWORD g_ps_listed[kPsListMax];  // listed roots, in the driver's order
static DWORD g_ps_listed_n;
static std::vector<DWORD> g_ps_order;  // predicted roots with work, in order
static std::vector<std::pair<DWORD, DWORD> > g_ps_oldmap;  // cached roots
static DWORD g_ps_unlisted;  // touched roots with predicted work in no list
static DWORD g_ps2_exact_win, g_ps2_order_win, g_ps2_list0_win;
static ULONGLONG g_ps_listed_win, g_ps_list_ticks_win, g_ps_unlisted_win;
static ULONGLONG g_ps2_tot_exact, g_ps2_tot_order, g_ps2_tot_list0,
    g_ps2_tot_unlisted;
static int g_ps2_details;

// The driver's root lists in its order: the loose list ([[0x60464C]+0x28]),
// then for each scene ([[0x60464C]+0x18], linked) its lists at +8 and +0x1C.
// Each list ends at the node whose link is 0 (not visited), as in LooseLoopC
// and SceneLoopC. false: unreadable or over the limit.
static bool PsReadLists(void) {
  g_ps_listed_n = 0;
  __try {
    DWORD mgr = GameDword(0x0060464C);
    for (DWORD x = GameDword(mgr + 0x28); x && GameDword(x); x = GameDword(x)) {
      if (g_ps_listed_n >= kPsListMax) return false;
      g_ps_listed[g_ps_listed_n++] = x;
    }
    for (DWORD s = GameDword(mgr + 0x18); s && GameDword(s); s = GameDword(s)) {
      for (int k = 0; k < 2; k++)
        for (DWORD y = GameDword(s + (k ? 0x1C : 0x08)); y && GameDword(y);
             y = GameDword(y)) {
          if (g_ps_listed_n >= kPsListMax) return false;
          g_ps_listed[g_ps_listed_n++] = y;
        }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
  return true;
}

static const struct PsSeg* PsFindSeg(DWORD r);
static long PsFindIdx(const std::vector<std::pair<DWORD, DWORD> >& v, DWORD r);

// Predicted order of the roots with work: listed roots in list order, each
// kept if it was touched and has predicted nodes, or was cached and not
// touched; then the cached roots of the list after the scenes, in cached
// order. Touched roots with predicted nodes in no list are dropped (counted).
static bool PsBuildOrder(void) {
  if (!PsReadLists()) return false;
  g_ps_oldmap.clear();
  for (size_t i = 0; i < g_croots.size(); i++)
    g_ps_oldmap.push_back(
        std::make_pair(g_croots[i].root, static_cast<DWORD>(i)));
  std::sort(g_ps_oldmap.begin(), g_ps_oldmap.end());
  static std::vector<DWORD> found;  // touched roots seen in a list
  found.clear();
  g_ps_order.clear();
  for (DWORD i = 0; i < g_ps_listed_n; i++) {
    DWORD r = g_ps_listed[i];
    const PsSeg* s = PsFindSeg(r);
    if (s) {
      found.push_back(r);
      if (s->e > s->b) g_ps_order.push_back(r);
    } else if (PsFindIdx(g_ps_oldmap, r) >= 0) {
      g_ps_order.push_back(r);
    }
  }
  for (size_t i = 0; i < g_croots.size(); i++)
    if (g_croots[i].list == 0) {
      const PsSeg* s = PsFindSeg(g_croots[i].root);
      if (s) found.push_back(g_croots[i].root);
      if (!s || s->e > s->b) g_ps_order.push_back(g_croots[i].root);
    }
  std::sort(found.begin(), found.end());
  g_ps_unlisted = 0;
  for (size_t i = 0; i < g_ps_seg.size(); i++)
    if (g_ps_seg[i].e > g_ps_seg[i].b &&
        !std::binary_search(found.begin(), found.end(), g_ps_seg[i].root))
      g_ps_unlisted++;
  return true;
}

static bool PsDeadAfter(const std::vector<std::pair<DWORD, DWORD> >& dead,
                        DWORD n, DWORD seq) {
  // dead: (node, sequence) sorted by node. True if n was destroyed after
  // record number seq.
  std::vector<std::pair<DWORD, DWORD> >::const_iterator it = std::lower_bound(
      dead.begin(), dead.end(), std::make_pair(n, static_cast<DWORD>(0)));
  for (; it != dead.end() && it->first == n; ++it)
    if (it->second > seq) return true;
  return false;
}

// Start of every frame: takes the records made since the last walk started
// (and clears them). On a rebuild frame with a valid cache (evaluate), predicts
// the touched roots' nodes by dry walks. Runs before the walk timer.
static void PsBegin(bool evaluate, DWORD dirty_mask) {
  LONG n = g_ps_n;
  if (n > kPsMax) n = kPsMax;
  LONG nd = g_ps_dead_n;
  if (nd > kPsDeadMax) nd = kPsDeadMax;
  bool over = g_ps_over != 0, unloc = g_ps_unloc != 0;
  g_ps_armed = false;
  static std::vector<std::pair<DWORD, DWORD> > dead, cand;  // (node, seq)
  dead.clear();
  cand.clear();
  if (evaluate && !over && !unloc && !(dirty_mask & 0x80000000u)) {
    for (LONG k = 0; k < nd; k++)
      dead.push_back(std::make_pair(g_ps_dead_node[k], g_ps_dead_seq[k]));
    for (LONG k = 0; k < n; k++) {
      if (g_ps_rec_root[k])
        cand.push_back(std::make_pair(g_ps_rec_root[k], static_cast<DWORD>(k)));
      if (g_ps_rec_node[k])  // looked up below, if still alive
        cand.push_back(std::make_pair(g_ps_rec_node[k] | 1u,
                                      static_cast<DWORD>(k)));  // tag bit 0
    }
  }
  g_ps_n = 0;
  g_ps_dead_n = 0;
  g_ps_over = 0;
  g_ps_unloc = 0;
  if (!evaluate) return;
  g_ps_rebuild_win++;
  g_ps_tot_rebuild++;
  if (over) {
    g_ps_other_win++;
    g_ps_tot_over++;
    return;
  }
  if (unloc) {
    g_ps_unloc_win++;
    g_ps_tot_unloc++;
    return;
  }
  if (dirty_mask & 0x80000000u) {  // a cached frame fell back: cause unknown
    g_ps_force_win++;
    g_ps_tot_force++;
    return;
  }
  unsigned __int64 t0 = __rdtsc();
  std::sort(dead.begin(), dead.end());
  // Resolve the nodes to look up again (skip those destroyed since), keep for
  // each root the latest record number at which it was alive.
  static std::vector<std::pair<DWORD, DWORD> > roots;  // (root, alive seq)
  roots.clear();
  for (size_t i = 0; i < cand.size(); i++) {
    DWORD v = cand[i].first, seq = cand[i].second;
    if (v & 1u) {  // node to look up (nodes are aligned, bit 0 is free)
      DWORD node = v & ~1u;
      if (PsDeadAfter(dead, node, seq)) continue;
      DWORD r = PsRootOf(node);
      if (r) roots.push_back(std::make_pair(r, static_cast<DWORD>(n)));
    } else {
      roots.push_back(std::make_pair(v, seq));
    }
  }
  std::sort(roots.begin(), roots.end());
  g_ps_seg.clear();
  g_ps_pred_n = 0;
  g_ps_visits = 0;
  for (size_t i = 0; i < roots.size();) {
    DWORD r = roots[i].first, alive = 0;
    for (; i < roots.size() && roots[i].first == r; i++)
      if (roots[i].second > alive) alive = roots[i].second;
    PsSeg s = {r, g_ps_pred_n, g_ps_pred_n};
    if (!PsDeadAfter(dead, r, alive)) {  // destroyed root: no nodes
      if (!PsDryWalk(r)) {
        g_ps_other_win++;
        g_ps_tot_fault++;
        return;
      }
      s.e = g_ps_pred_n;
    }
    g_ps_seg.push_back(s);
  }
  g_ps_ticks_win += __rdtsc() - t0;
  unsigned __int64 t1 = __rdtsc();  // v1.19.26: root lists, timed apart
  bool lists_ok = PsBuildOrder();
  g_ps_list_ticks_win += __rdtsc() - t1;
  if (!lists_ok) {
    g_ps_other_win++;
    g_ps_tot_fault++;
    return;
  }
  g_ps_listed_win += g_ps_listed_n;
  g_ps_unlisted_win += g_ps_unlisted;
  if (g_ps_unlisted) g_ps2_tot_unlisted++;
  g_ps_armed_win++;
  g_ps_roots_win += g_ps_seg.size();
  g_ps_visits_win += g_ps_visits;
  g_ps_armed = true;
}

static const PsSeg* PsFindSeg(DWORD r) {
  size_t lo = 0, hi = g_ps_seg.size();
  while (lo < hi) {
    size_t m = (lo + hi) / 2;
    if (g_ps_seg[m].root < r)
      lo = m + 1;
    else
      hi = m;
  }
  return (lo < g_ps_seg.size() && g_ps_seg[lo].root == r) ? &g_ps_seg[lo] : 0;
}
static long PsFindIdx(const std::vector<std::pair<DWORD, DWORD> >& v, DWORD r) {
  std::vector<std::pair<DWORD, DWORD> >::const_iterator it = std::lower_bound(
      v.begin(), v.end(), std::make_pair(r, static_cast<DWORD>(0)));
  return (it != v.end() && it->first == r) ? static_cast<long>(it->second) : -1;
}
static void PsMiss(const char* what, DWORD root, long a, long b) {
  if (g_ps_details >= 60) return;
  g_ps_details++;
  Log(g_cache_log,
      "PATCH-MISS frame %lu: %s, root %08lX (actual %ld nodes, predicted "
      "%ld)\n",
      g_frame_no, what, root, a, b);
}

// Next root after a in its list (the list link is the node's first field; the
// node whose link is 0 ends the list) that is in `keep`. 0: the list ended
// first; 1: not found within the scan limit or unreadable.
static DWORD PsNextKept(DWORD a,
                        const std::vector<std::pair<DWORD, DWORD> >& keep) {
  __try {
    DWORD y = GameDword(a);
    for (int s = 0; s < 4096; s++) {
      if (!y || !GameDword(y)) return 0;
      if (PsFindIdx(keep, y) >= 0) return y;
      y = GameDword(y);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  return 1;
}

// True if the nodes that did work (g_actual[b, e)) appear in list p[pb, pe) in
// the same order. Extra nodes in p are allowed: the cached walk checks every
// node's activity itself (as SimulateCached does).
static bool PsCovers(DWORD b, DWORD e, const DWORD* p, DWORD pb, DWORD pe) {
  DWORD j = pb;
  for (DWORD i = b; i < e; i++) {
    DWORD a = g_actual[i];
    while (j < pe && p[j] != a) j++;
    if (j == pe) return false;
    j++;
  }
  return true;
}

// After the full walk of a rebuild frame, before RebuildCache: the prediction
// against what actually did work (g_frame_roots / g_actual), with the old cache
// (g_croots / g_cache) for the roots no change touched.
static void PsCompare(void) {
  g_ps_armed = false;
  if (g_resume_idx >= 0 || g_walk_dirty_new) {  // changed during the walk
    g_ps_walkchg_win++;
    g_ps_tot_walkchg++;
    return;
  }
  g_ps_compared = true;
  g_ps_cmp_win++;
  g_ps_tot_cmp++;
  static std::vector<std::pair<DWORD, DWORD> > old, work;  // (root, index)
  old.clear();
  work.clear();
  for (size_t i = 0; i < g_croots.size(); i++)
    old.push_back(std::make_pair(g_croots[i].root, static_cast<DWORD>(i)));
  std::sort(old.begin(), old.end());
  for (size_t q = 0; q < g_frame_roots.size(); q++)
    if (g_frame_roots[q].e > g_frame_roots[q].b)
      work.push_back(
          std::make_pair(g_frame_roots[q].root, static_cast<DWORD>(q)));
  std::sort(work.begin(), work.end());
  static std::vector<std::pair<DWORD, DWORD> > kept;  // cached and did work
  kept.clear();
  for (size_t i = 0; i < old.size(); i++)
    if (PsFindIdx(work, old[i].first) >= 0) kept.push_back(old[i]);
  bool bad_keep = false, bad_rewalk = false, missing = false, extra = false,
       lost = false, order = false, newpos = false;
  long last_old = -1;
  for (size_t q = 0; q < g_frame_roots.size(); q++) {
    const RootRec& L = g_frame_roots[q];
    if (L.e <= L.b) continue;
    long na = static_cast<long>(L.e - L.b);
    const PsSeg* s = PsFindSeg(L.root);
    long oi = PsFindIdx(old, L.root);
    if (oi >= 0) {  // root order among the roots that were cached
      if (oi < last_old) {
        if (!order) PsMiss("root order changed", L.root, na, -1);
        order = true;
      }
      last_old = oi;
    }
    if (s) {
      long np = static_cast<long>(s->e - s->b);
      if (!PsCovers(L.b, L.e, g_ps_pred, s->b, s->e)) {
        if (!bad_rewalk) PsMiss("re-walked root differs", L.root, na, np);
        bad_rewalk = true;
      }
      if (oi < 0) {  // a new root: is it placed before the right kept root?
        DWORD want = PsNextKept(L.root, kept);
        if (want == 1) {
          g_ps_tot_newpos_unknown++;
        } else {
          DWORD got = 0;  // next root with work after it that was cached
          size_t q2 = q + 1;
          for (; q2 < g_frame_roots.size(); q2++)
            if (g_frame_roots[q2].e > g_frame_roots[q2].b &&
                PsFindIdx(kept, g_frame_roots[q2].root) >= 0) {
              got = g_frame_roots[q2].root;
              break;
            }
          bool ok;
          if (want)
            ok = got == want;
          else  // list ended: the next kept root must be in another list
            ok = !got || g_frame_roots[q2].list != L.list ||
                 g_frame_roots[q2].scene != L.scene;
          if (!ok) {
            if (!newpos) PsMiss("new root placed wrongly", L.root, na, np);
            newpos = true;
          }
        }
      }
    } else if (oi >= 0) {
      const RootRec& C = g_croots[oi];
      long nc = static_cast<long>(C.e - C.b);
      if (!PsCovers(L.b, L.e, &g_cache[0], C.b, C.e)) {
        if (!bad_keep) PsMiss("untouched root changed", L.root, na, nc);
        bad_keep = true;
      }
    } else {
      if (!missing) PsMiss("root with work not predicted", L.root, na, 0);
      missing = true;
    }
  }
  for (size_t i = 0; i < g_ps_seg.size(); i++)  // predicted work, none done
    if (g_ps_seg[i].e > g_ps_seg[i].b &&
        PsFindIdx(work, g_ps_seg[i].root) < 0) {
      if (!extra)
        PsMiss("predicted root did no work", g_ps_seg[i].root, 0,
               static_cast<long>(g_ps_seg[i].e - g_ps_seg[i].b));
      extra = true;
    }
  // Cached, untouched, no work this frame: harmless (its nodes are checked and
  // skipped), counted for information only.
  for (size_t i = 0; i < g_croots.size() && !lost; i++)
    if (!PsFindSeg(g_croots[i].root) && PsFindIdx(work, g_croots[i].root) < 0)
      lost = true;
  if (bad_keep) g_ps_tot_bad_keep++;
  if (bad_rewalk) g_ps_tot_bad_rewalk++;
  if (missing) g_ps_tot_missing++;
  if (extra) g_ps_tot_extra++;
  if (lost) g_ps_tot_lost++;
  if (order) g_ps_tot_order++;
  if (newpos) g_ps_tot_newpos++;
  if (bad_keep) g_ps_bad_keep_win++;
  if (bad_rewalk) g_ps_bad_rewalk_win++;
  if (missing || extra) g_ps_bad_roots_win++;
  if (order || newpos) g_ps_bad_order_win++;
  if (!(bad_keep || bad_rewalk || missing || extra || order || newpos)) {
    g_ps_exact_win++;
    g_ps_tot_exact++;
  }
  // v1.19.26 (step 2a): the walk's roots with work, in order, must appear in
  // the predicted order (extra predicted roots allowed: their nodes are
  // checked and skipped), and every root's nodes must be covered as above.
  bool order2 = false, list0 = false;
  size_t j = 0;
  for (size_t q = 0; q < g_frame_roots.size(); q++) {
    const RootRec& L = g_frame_roots[q];
    if (L.e <= L.b) continue;
    if (L.list == 0) list0 = true;
    while (j < g_ps_order.size() && g_ps_order[j] != L.root) j++;
    if (j == g_ps_order.size()) {
      if (g_ps2_details < 60) {
        g_ps2_details++;
        Log(g_cache_log,
            "PATCH2-MISS frame %lu: root %08lX (list %u) did work but is not "
            "in the predicted order at that place (predicted %lu roots, %s, "
            "%s)\n",
            g_frame_no, L.root, static_cast<unsigned>(L.list),
            static_cast<unsigned long>(g_ps_order.size()),
            PsFindSeg(L.root) ? "touched" : "not touched",
            PsFindIdx(old, L.root) >= 0 ? "cached" : "not cached");
      }
      order2 = true;
      break;
    }
    j++;
  }
  if (list0) {
    g_ps2_list0_win++;
    g_ps2_tot_list0++;
  }
  if (order2) {
    g_ps2_order_win++;
    g_ps2_tot_order++;
  }
  if (!(bad_keep || bad_rewalk || missing || order2)) {
    g_ps2_exact_win++;
    g_ps2_tot_exact++;
  }
}

// Totals line in X3Perf.log (every 60 s, with the other totals).
static void PsTotals(double secs) {
  if (!g_ps) return;
  Log(g_log,
      "# patch shadow at %.1f s: rebuild frames %I64u, compared %I64u, exact "
      "%I64u; not compared: unlocalized change %I64u, cached frame fell back "
      "%I64u, change during the walk %I64u, too many records %I64u, unreadable "
      "%I64u; wrong: untouched root changed %I64u, re-walked root differs "
      "%I64u, root with work not predicted %I64u, predicted root did no work "
      "%I64u, root order %I64u, new root placed wrongly %I64u (place not "
      "found %I64u); for information: untouched cached root did no work "
      "%I64u. With the root lists (v1.19.26): exact %I64u, roots with work "
      "not in the predicted order %I64u; frames with a root of the list after "
      "the scenes %I64u, frames with touched roots in no list %I64u\n",
      secs, g_ps_tot_rebuild, g_ps_tot_cmp, g_ps_tot_exact, g_ps_tot_unloc,
      g_ps_tot_force, g_ps_tot_walkchg, g_ps_tot_over, g_ps_tot_fault,
      g_ps_tot_bad_keep, g_ps_tot_bad_rewalk, g_ps_tot_missing, g_ps_tot_extra,
      g_ps_tot_order, g_ps_tot_newpos, g_ps_tot_newpos_unknown, g_ps_tot_lost,
      g_ps2_tot_exact, g_ps2_tot_order, g_ps2_tot_list0, g_ps2_tot_unlisted);
}
