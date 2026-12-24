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
// v1.19.29 (step 2b, first half, still a shadow): the same order without
// reading the lists (PsIncOrder). The root lists are doubly linked (link +0,
// back link +4; the list header holds the first node, then 0, then the last
// node, so the node whose link is 0 is the header + 4). Starting from the
// cached roots' order: a touched root is in a list if its neighbours point back
// to it, and its place is found by following its links to the next cached
// root that no change touched (or the list's end, which names the list); a
// list whose relevant order a sort changed (SortPost records the list) is read
// in full. Compared with the full read (agreement) and with the walk (third
// result), timed apart. The full read stays as the reference.
// v1.19.30 (measurement, before using the patched cache): when the cache is
// used live, the driver still visits the roots in list order, so a patched
// frame needs only: walk the touched roots, replay the untouched cached roots,
// skip the rest. Two things decide whether that is safe and worth it: (1) roots
// that did work but were neither touched nor cached (PATCH-MISSING lines, each
// with the root's recent cache history and the recorded changes inside it), and
// (2) the full walk's time split by kind of root (PsTimeRoot: touched, cached
// and untouched, other), from which a patched frame's cost is estimated.
// v1.19.31 (builder shadow, before going live): on each compared rebuild frame
// the cache a live patched frame would leave behind is assembled (PcBuild):
// roots in the walk's own order; touched roots and watched roots (roots seen
// doing work while neither touched nor cached) take the nodes this walk
// recorded, as a live walk of them would; other cached roots keep their cached
// nodes (replayed); every other root is skipped. Its relevant set (each cached
// node, and its parent chain as ancestors) is built as a live frame would build
// it, and both are timed. Then, not timed: would the patched cache miss work
// (a root not walked and not cached that did work; a replayed root whose cached
// nodes no longer cover its work), and does its relevant set hold every entry,
// with at least the same flags, of the set the full walk built (an entry missing
// there could let a change hook wrongly say "not dirty"). Nothing here changes
// what the game runs; the real cache is still rebuilt from the full walk.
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
// v1.19.29: root lists whose relevant order a sort changed since the last walk
// (SortPost). More than kPsSortMax: the incremental order falls back.
constexpr int kPsSortMax = 64;
static DWORD g_ps_sorted[kPsSortMax];
static volatile LONG g_ps_sorted_n;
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

// v1.19.29: SortPost changed the relevant order of the list with header h.
static void PsRecordSorted(DWORD h) {
  LONG n = g_ps_sorted_n;
  for (LONG k = 0; k < n && k < kPsSortMax; k++)
    if (g_ps_sorted[k] == h) return;
  LONG k = InterlockedIncrement(&g_ps_sorted_n) - 1;
  if (k < kPsSortMax) g_ps_sorted[k] = h;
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

// --- v1.19.29: root order without reading the lists (step 2b, shadow) ---
constexpr DWORD kPsAnchorWalk = 256;  // links followed per touched root
constexpr int kPsHashBits = 16;       // cached-root table: 65,536 slots
constexpr DWORD kPsHashMask = (1u << kPsHashBits) - 1;
static DWORD g_ps_hkey[1 << kPsHashBits], g_ps_hval[1 << kPsHashBits],
    g_ps_hgen[1 << kPsHashBits];
static DWORD g_ps_gen;
static bool g_ps_hash_fresh;  // v1.19.30: the table was built this frame
static DWORD g_ps_sorted_snap[kPsSortMax];  // this frame's sorted lists
static LONG g_ps_sorted_snap_n;
static bool g_ps_sorted_over;
struct PsIns {        // a touched root and where it goes
  DWORD anchor;       // the cached root it goes before, or a list end (h + 4)
  DWORD dist;         // links from the root to the anchor
  DWORD root, hdr;    // hdr: header of the anchor's list (0 unknown)
};
static bool PsInsLess(const PsIns& a, const PsIns& b) {
  return a.anchor != b.anchor ? a.anchor < b.anchor : a.dist > b.dist;
}
struct PsListSeg {  // cached roots of one root list: g_croots[b, e)
  DWORD hdr, b, e;
};
static std::vector<PsIns> g_ps_ins;
static std::vector<PsListSeg> g_ps_lsegs;
static std::vector<DWORD> g_ps3_order;  // predicted roots with work, in order
static std::vector<std::pair<DWORD, bool> > g_ps3_member;  // (root, listed)
static DWORD g_ps3_unlisted, g_ps3_unknown, g_ps3_used;
static DWORD g_ps3_exact_win, g_ps3_order_win, g_ps3_agree_win,
    g_ps3_fallback_win, g_ps3_member_bad_win;
static ULONGLONG g_ps3_ticks_win, g_ps3_sorted_win, g_ps3_unknown_win;
static ULONGLONG g_ps3_tot_exact, g_ps3_tot_order, g_ps3_tot_agree,
    g_ps3_tot_fallback, g_ps3_tot_member_bad, g_ps3_tot_sorted,
    g_ps3_tot_unknown;
static int g_ps3_details;

static inline DWORD PsHash(DWORD k) {
  return (k * 2654435761u) >> (32 - kPsHashBits);
}
static void PsHashPut(DWORD k, DWORD v) {
  DWORD h = PsHash(k);
  while (g_ps_hgen[h] == g_ps_gen && g_ps_hkey[h] != k) h = (h + 1) & kPsHashMask;
  g_ps_hgen[h] = g_ps_gen;
  g_ps_hkey[h] = k;
  g_ps_hval[h] = v;
}
// Index of cached root k in g_croots, or -1.
static long PsHashGet(DWORD k) {
  DWORD h = PsHash(k);
  while (g_ps_hgen[h] == g_ps_gen) {
    if (g_ps_hkey[h] == k) return static_cast<long>(g_ps_hval[h]);
    h = (h + 1) & kPsHashMask;
  }
  return -1;
}
// Header of the root list a cached root came from (0 for the list after the
// scenes, which is not read).
static DWORD PsHeaderOf(const RootRec& r) {
  if (r.list == 1) return GameDword(0x0060464C) + 0x28;
  if (r.list == 2) return r.scene + 0x08;
  if (r.list == 3) return r.scene + 0x1C;
  return 0;
}
static bool PsWasSorted(DWORD h) {
  for (LONG k = 0; k < g_ps_sorted_snap_n; k++)
    if (g_ps_sorted_snap[k] == h) return true;
  return false;
}
// The touched roots placed before cached root (or list end) a, in order.
static void PsEmitAnchored(DWORD a) {
  PsIns key = {a, 0xFFFFFFFFu, 0, 0};
  std::vector<PsIns>::const_iterator it =
      std::lower_bound(g_ps_ins.begin(), g_ps_ins.end(), key, PsInsLess);
  for (; it != g_ps_ins.end() && it->anchor == a; ++it) {
    g_ps3_order.push_back(it->root);
    g_ps3_used++;
  }
}
// One root list in the predicted order. Sorted lists are read in full with the
// rule of PsBuildOrder; the others are the cached roots of the list in cached
// order, without the touched ones, with the touched roots inserted before
// their anchors and at the list's end.
static void PsEmitList(DWORD h) {
  if (PsWasSorted(h)) {
    g_ps3_sorted_win++;
    g_ps3_tot_sorted++;
    for (DWORD y = GameDword(h); y && GameDword(y); y = GameDword(y)) {
      const PsSeg* s = PsFindSeg(y);
      if (s) {
        if (s->e > s->b) g_ps3_order.push_back(y);
      } else if (PsHashGet(y) >= 0) {
        g_ps3_order.push_back(y);
      }
    }
    for (size_t i = 0; i < g_ps_ins.size(); i++)  // read with the list
      if (g_ps_ins[i].hdr == h) g_ps3_used++;
    return;
  }
  for (size_t k = 0; k < g_ps_lsegs.size(); k++)
    if (g_ps_lsegs[k].hdr == h) {
      for (DWORD i = g_ps_lsegs[k].b; i < g_ps_lsegs[k].e; i++) {
        DWORD r = g_croots[i].root;
        PsEmitAnchored(r);
        if (!PsFindSeg(r)) g_ps3_order.push_back(r);
      }
      break;
    }
  PsEmitAnchored(h + 4);
}
// Predicted order of the roots with work without reading the root lists (see
// the file header). false: fall back to the full read (a touched root's place
// not found within kPsAnchorWalk links, too many sorts or cached roots, or
// unreadable memory).
static bool PsIncOrder(void) {
  g_ps3_order.clear();
  g_ps3_member.clear();
  g_ps3_unlisted = g_ps3_unknown = g_ps3_used = 0;
  if (g_ps_sorted_over || g_croots.size() > (1u << (kPsHashBits - 1)))
    return false;
  if (++g_ps_gen == 0) {
    memset(g_ps_hgen, 0, sizeof(g_ps_hgen));
    g_ps_gen = 1;
  }
  for (size_t i = 0; i < g_croots.size(); i++)
    PsHashPut(g_croots[i].root, static_cast<DWORD>(i));
  g_ps_hash_fresh = true;  // v1.19.30
  g_ps_ins.clear();
  g_ps_lsegs.clear();
  __try {
    // Cached roots by list (g_croots is in the driver's order, so each list's
    // roots are one run).
    for (size_t i = 0; i < g_croots.size();) {
      DWORD h = PsHeaderOf(g_croots[i]);
      size_t b = i;
      for (; i < g_croots.size() && PsHeaderOf(g_croots[i]) == h; i++) {
      }
      if (h) {
        PsListSeg ls = {h, static_cast<DWORD>(b), static_cast<DWORD>(i)};
        g_ps_lsegs.push_back(ls);
      }
    }
    for (size_t i = 0; i < g_ps_seg.size(); i++) {
      const PsSeg& s = g_ps_seg[i];
      if (s.e <= s.b) continue;  // touched, no work: not in the order
      DWORD r = s.root;
      long ci = PsHashGet(r);
      if (ci >= 0 && g_croots[ci].list == 0) continue;  // see the list-0 loop
      if (ci >= 0 && PsWasSorted(PsHeaderOf(g_croots[ci])))
        continue;  // its list is read in full
      DWORD nx = GameDword(r), pv = GameDword(r + 4);
      bool listed = nx && pv && GameDword(nx + 4) == r && GameDword(pv) == r;
      g_ps3_member.push_back(std::make_pair(r, listed));
      if (!listed) {
        g_ps3_unlisted++;
        continue;
      }
      DWORD y = nx, d = 1, anchor = 0, hdr = 0;
      for (;;) {
        if (!GameDword(y)) {  // the list's end: header + 4
          anchor = y;
          hdr = y - 4;
          break;
        }
        long k = PsHashGet(y);
        if (k >= 0) {
          DWORD kh = PsHeaderOf(g_croots[k]);
          // a cached root no change touched, or any cached root of a list that
          // is read in full
          if (!PsFindSeg(y) || PsWasSorted(kh)) {
            anchor = y;
            hdr = kh;
            break;
          }
        }
        if (++d > kPsAnchorWalk) return false;
        y = GameDword(y);
      }
      PsIns in = {anchor, d, r, hdr};
      g_ps_ins.push_back(in);
    }
    std::sort(g_ps_ins.begin(), g_ps_ins.end(), PsInsLess);
    DWORD mgr = GameDword(0x0060464C);
    PsEmitList(mgr + 0x28);
    for (DWORD sc = GameDword(mgr + 0x18); sc && GameDword(sc);
         sc = GameDword(sc)) {
      PsEmitList(sc + 0x08);
      PsEmitList(sc + 0x1C);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
  for (size_t i = 0; i < g_croots.size(); i++)  // as PsBuildOrder
    if (g_croots[i].list == 0) {
      const PsSeg* s = PsFindSeg(g_croots[i].root);
      if (!s || s->e > s->b) g_ps3_order.push_back(g_croots[i].root);
    }
  g_ps3_unknown = static_cast<DWORD>(g_ps_ins.size()) - g_ps3_used;
  return true;
}
// v1.19.29: checks the incremental order against the full read (same frame):
// agreement of the two orders and of each touched root's list membership.
static void PsIncCheck(void) {
  if (g_ps3_order == g_ps_order) {
    g_ps3_agree_win++;
    g_ps3_tot_agree++;
  } else if (g_ps3_details < 40) {
    g_ps3_details++;
    size_t i = 0;
    while (i < g_ps3_order.size() && i < g_ps_order.size() &&
           g_ps3_order[i] == g_ps_order[i])
      i++;
    DWORD a = i < g_ps3_order.size() ? g_ps3_order[i] : 0,
          b = i < g_ps_order.size() ? g_ps_order[i] : 0;
    long ca = a ? PsHashGet(a) : -1, cb = b ? PsHashGet(b) : -1;
    Log(g_cache_log,
        "PATCH3-DIFF frame %lu: orders differ at %lu of %lu / %lu (lists "
        "read): incremental %08lX (%s, %s, list %d), lists %08lX (%s, %s, "
        "list %d); sorted lists %ld, touched roots placed %lu\n",
        g_frame_no, static_cast<unsigned long>(i),
        static_cast<unsigned long>(g_ps3_order.size()),
        static_cast<unsigned long>(g_ps_order.size()), a,
        a && PsFindSeg(a) ? "touched" : "not touched",
        ca >= 0 ? "cached" : "not cached",
        ca >= 0 ? static_cast<int>(g_croots[ca].list) : -1, b,
        b && PsFindSeg(b) ? "touched" : "not touched",
        cb >= 0 ? "cached" : "not cached",
        cb >= 0 ? static_cast<int>(g_croots[cb].list) : -1,
        static_cast<long>(g_ps_sorted_snap_n),
        static_cast<unsigned long>(g_ps_ins.size()));
  }
  // Each touched root with work: placed in the incremental order (in a list
  // the driver walks) exactly when the full read found it in such a list.
  // Roots linked into a list the driver does not walk count as in no list in
  // both (the first build compared the link test alone and counted those).
  static std::vector<DWORD> listed, placed;  // sorted copies
  listed.assign(g_ps_listed, g_ps_listed + g_ps_listed_n);
  std::sort(listed.begin(), listed.end());
  placed.assign(g_ps3_order.begin(), g_ps3_order.end());
  std::sort(placed.begin(), placed.end());
  bool bad = false;
  for (size_t i = 0; i < g_ps3_member.size(); i++) {
    DWORD r = g_ps3_member[i].first;
    if (std::binary_search(listed.begin(), listed.end(), r) !=
        std::binary_search(placed.begin(), placed.end(), r))
      bad = true;
  }
  if (bad) {
    g_ps3_member_bad_win++;
    g_ps3_tot_member_bad++;
  }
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
// --- v1.19.30: missing roots and per-root walk time ---
constexpr int kPsMissingMax = 300;  // PATCH-MISSING lines per session
static int g_ps_missing_lines;
static std::vector<std::pair<DWORD, DWORD> > g_ps_rec_res;  // (node, root)
// Frame number of the last cache a root was in (diagnostics only; a full
// table overwrites, so "never" can also mean "forgotten").
constexpr int kPsLastBits = 17;
constexpr DWORD kPsLastMask = (1u << kPsLastBits) - 1;
static DWORD g_ps_lkey[1 << kPsLastBits], g_ps_lval[1 << kPsLastBits];
static DWORD g_ps_last_dead_n;  // dead records of this frame (for the log)
static ULONGLONG g_pw_ticks_touched_win, g_pw_ticks_cached_win,
    g_pw_ticks_other_win;
static DWORD g_pw_frames_win;
static ULONGLONG g_ps_tot_missing_roots;
// v1.19.31: roots seen doing work while neither touched nor cached (sorted). A
// live patched frame always walks them.
constexpr size_t kPcWatchMax = 256;
static std::vector<DWORD> g_pc_watch;
static ULONGLONG g_pw_ticks_watch_win;  // full-walk time of watched roots
static bool PcWatched(DWORD r) {
  return std::binary_search(g_pc_watch.begin(), g_pc_watch.end(), r);
}

static void PsLastPut(DWORD k, DWORD v) {
  DWORD h = (k * 2654435761u) >> (32 - kPsLastBits);
  for (DWORD p = 0; p < 16; p++) {
    DWORD i = (h + p) & kPsLastMask;
    if (!g_ps_lkey[i] || g_ps_lkey[i] == k) {
      g_ps_lkey[i] = k;
      g_ps_lval[i] = v;
      return;
    }
  }
  g_ps_lkey[h] = k;
  g_ps_lval[h] = v;
}
static DWORD PsLastGet(DWORD k) {
  DWORD h = (k * 2654435761u) >> (32 - kPsLastBits);
  for (DWORD p = 0; p < 16; p++) {
    DWORD i = (h + p) & kPsLastMask;
    if (g_ps_lkey[i] == k) return g_ps_lval[i];
    if (!g_ps_lkey[i]) return 0;
  }
  return 0;
}
// Fields of a node for the log; 0xFFFFFFFF where unreadable.
static void PsNodeFields(DWORD n, DWORD* f) {
  static const DWORD kOff[5] = {0x0C, 0x12C, 0x1E4, 0x258, 0x25C};
  for (int i = 0; i < 5; i++) {
    f[i] = 0xFFFFFFFFu;
    __try {
      f[i] = GameDword(n + kOff[i]);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
  }
}
// One root that did work but was neither touched nor cached.
static void PsMissingDetail(const RootRec& L) {
  g_ps_tot_missing_roots++;
  if (g_ps_missing_lines >= kPsMissingMax) return;
  g_ps_missing_lines++;
  DWORD last = PsLastGet(L.root);
  int inside = 0;
  DWORD at_begin = 0;
  for (size_t i = 0; i < g_ps_rec_res.size(); i++)
    if (PsRootOf(g_ps_rec_res[i].first) == L.root) {
      inside++;
      at_begin = g_ps_rec_res[i].second;
    }
  DWORD first = L.e > L.b ? g_actual[L.b] : 0, f[5];
  PsNodeFields(first, f);
  Log(g_cache_log,
      "PATCH-MISSING frame %lu: root %08lX (list %d, scene %08lX) did work on "
      "%lu nodes, not touched, not cached; last in a cache: %s%lu; records "
      "this frame %lu (dead %lu), %d inside this root now (one resolved at "
      "frame start to %08lX); touched roots %lu; first active node %08lX "
      "[+0C %08lX +12C %08lX +1E4 %08lX +258 %08lX +25C %08lX]\n",
      g_frame_no, L.root, static_cast<int>(L.list), L.scene,
      static_cast<unsigned long>(L.e - L.b), last ? "frame " : "never (or "
      "forgotten) ", last, static_cast<unsigned long>(g_ps_rec_res.size()),
      static_cast<unsigned long>(g_ps_last_dead_n), inside, at_begin,
      static_cast<unsigned long>(g_ps_seg.size()), first, f[0], f[1], f[2],
      f[3], f[4]);
}
// Full-walk time of one root on a predicted rebuild frame, by kind.
static void PsTimeRoot(DWORD node, unsigned __int64 ticks) {
  if (PsFindSeg(node))
    g_pw_ticks_touched_win += ticks;
  else if (PcWatched(node))  // v1.19.31: walked by a live patched frame
    g_pw_ticks_watch_win += ticks;
  else if (PsHashGet(node) >= 0)
    g_pw_ticks_cached_win += ticks;
  else
    g_pw_ticks_other_win += ticks;
}

static void PsBegin(bool evaluate, DWORD dirty_mask) {
  LONG n = g_ps_n;
  if (n > kPsMax) n = kPsMax;
  LONG nd = g_ps_dead_n;
  if (nd > kPsDeadMax) nd = kPsDeadMax;
  bool over = g_ps_over != 0, unloc = g_ps_unloc != 0;
  g_ps_armed = false;
  g_ps_time_roots = false;  // v1.19.30
  g_ps_hash_fresh = false;
  g_ps_rec_res.clear();
  g_ps_last_dead_n = static_cast<DWORD>(nd);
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
  {  // v1.19.29: lists whose relevant order a sort changed
    LONG ns = g_ps_sorted_n;
    g_ps_sorted_over = ns > kPsSortMax;
    g_ps_sorted_snap_n = ns > kPsSortMax ? kPsSortMax : ns;
    for (LONG k = 0; k < g_ps_sorted_snap_n; k++)
      g_ps_sorted_snap[k] = g_ps_sorted[k];
    g_ps_sorted_n = 0;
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
      if (PsDeadAfter(dead, node, seq)) {
        g_ps_rec_res.push_back(std::make_pair(node, 1u));  // v1.19.30: dead
        continue;
      }
      DWORD r = PsRootOf(node);
      g_ps_rec_res.push_back(std::make_pair(node, r));  // v1.19.30
      if (r) roots.push_back(std::make_pair(r, static_cast<DWORD>(n)));
    } else {
      g_ps_rec_res.push_back(std::make_pair(v, v));  // v1.19.30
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
  unsigned __int64 t2 = __rdtsc();  // v1.19.29: incremental order, timed
  bool inc_ok = PsIncOrder();
  unsigned __int64 t3 = __rdtsc();
  g_ps3_ticks_win += t3 - t2;
  if (!inc_ok) {  // would need the full read: counted with its cost
    g_ps3_ticks_win += t2 - t1;
    g_ps3_order = g_ps_order;
    g_ps3_fallback_win++;
    g_ps3_tot_fallback++;
  } else {
    g_ps3_unknown_win += g_ps3_unknown;
    if (g_ps3_unknown) g_ps3_tot_unknown++;
  }
  PsIncCheck();
  g_ps_listed_win += g_ps_listed_n;
  g_ps_unlisted_win += g_ps_unlisted;
  if (g_ps_unlisted) g_ps2_tot_unlisted++;
  g_ps_armed_win++;
  g_ps_roots_win += g_ps_seg.size();
  g_ps_visits_win += g_ps_visits;
  g_ps_armed = true;
  if (g_ps_hash_fresh) {  // v1.19.30: time the full walk per kind of root
    g_ps_time_roots = true;
    g_pw_frames_win++;
  }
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

// --- v1.19.31: patched-cache builder (shadow) ---
static RelTable g_pc_rel;               // relevant set of the patched cache
static std::vector<RootRec> g_pc_roots;  // patched cache: roots ...
static std::vector<DWORD> g_pc_cache;    // ... and nodes
static ULONGLONG g_pc_ticks_win;
static DWORD g_pc_frames_win, g_pc_cover_bad_win, g_pc_keep_bad_win,
    g_pc_rel_bad_win, g_pc_miss_new_win, g_pc_miss_watch_win;
static ULONGLONG g_pc_tot_frames, g_pc_tot_skip, g_pc_tot_cover_bad,
    g_pc_tot_keep_bad, g_pc_tot_miss_new, g_pc_tot_miss_watch,
    g_pc_tot_rel_bad, g_pc_tot_rel_keys, g_pc_tot_rel_extra, g_pc_tot_rel_skip;
static int g_pc_details;

static BYTE PcRelGet(DWORD k) {
  const RelTable* t = &g_pc_rel;
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return t->flag[h];
    h = (h + 1) & (kRelSize - 1);
  }
}
// Cached node n (flag 1) and its parent chain (+0x18, flag 2) up to the root,
// stopping at the first ancestor already present, as RelAddActive does with
// the walker's stack (StackCheck: the two agree).
static void PcRelAdd(DWORD n) {
  RelTable* t = &g_pc_rel;
  if (!t->valid) return;
  RelInsert(t, n, 1);
  DWORD x = n;
  for (int d = 0; d < kMaxDepth; d++) {
    DWORD p = GameDword(x + 0x18);
    if (!p || !RelInsert(t, p, 2)) break;
    x = p;
  }
  if (t->count > kRelSize / 2) t->valid = false;
}
// The patched cache's relevant set (own function: SEH needs a frame without
// C++ objects to unwind). Unreadable memory: the set is marked invalid.
static void PcRelBuild(void) {
  const DWORD* c = g_pc_cache.empty() ? 0 : &g_pc_cache[0];
  DWORD n = static_cast<DWORD>(g_pc_cache.size());
  __try {
    for (DWORD i = 0; i < n; i++) PcRelAdd(c[i]);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_pc_rel.valid = false;
  }
}
static const char* PcKind(DWORD r) {
  return PsFindSeg(r) ? "touched"
         : PcWatched(r) ? "watched"
         : PsHashGet(r) >= 0 ? "cached"
                             : "other";
}
// After the full walk of a compared rebuild frame, before RebuildCache: the
// cache a live patched frame would have left (see the file header), its
// relevant set, and the checks.
static void PcBuild(void) {
  if (!g_ps_hash_fresh) {  // cached-root table not built this frame
    g_pc_tot_skip++;
    return;
  }
  unsigned __int64 t0 = __rdtsc();
  g_pc_roots.clear();
  g_pc_cache.clear();
  static std::vector<DWORD> newmiss;
  newmiss.clear();
  bool keep_bad = false;
  DWORD miss_new = 0, miss_watch = 0, keep_root = 0;
  for (size_t q = 0; q < g_frame_roots.size(); q++) {
    const RootRec& L = g_frame_roots[q];
    RootRec r = L;
    r.rel = true;
    bool touched = PsFindSeg(L.root) != 0;
    long ci = PsHashGet(L.root);
    if (touched || PcWatched(L.root)) {  // walked: the nodes this walk recorded
      if (L.e <= L.b) continue;
      if (!touched && ci < 0) miss_watch++;  // missed without the watch list
      r.b = static_cast<DWORD>(g_pc_cache.size());
      g_pc_cache.insert(g_pc_cache.end(), g_actual.begin() + L.b,
                        g_actual.begin() + L.e);
      r.e = static_cast<DWORD>(g_pc_cache.size());
    } else if (ci >= 0) {  // replayed: its cached nodes
      const RootRec& C = g_croots[ci];
      r.b = static_cast<DWORD>(g_pc_cache.size());
      g_pc_cache.insert(g_pc_cache.end(), g_cache.begin() + C.b,
                        g_cache.begin() + C.e);
      r.e = static_cast<DWORD>(g_pc_cache.size());
      if (L.e > L.b && !PsCovers(L.b, L.e, &g_cache[0], C.b, C.e)) {
        keep_bad = true;
        if (!keep_root) keep_root = L.root;
      }
    } else {  // skipped
      if (L.e > L.b) {
        miss_new++;
        newmiss.push_back(L.root);
      }
      continue;
    }
    g_pc_roots.push_back(r);
  }
  if (++g_pc_rel.cur_gen == 0) {
    memset(g_pc_rel.gen, 0, sizeof(g_pc_rel.gen));
    g_pc_rel.cur_gen = 1;
  }
  g_pc_rel.count = 0;
  g_pc_rel.valid = true;
  PcRelBuild();
  g_pc_ticks_win += __rdtsc() - t0;
  g_pc_frames_win++;
  g_pc_tot_frames++;
  // Checks (not timed).
  bool cover_bad = keep_bad || miss_new;
  if (keep_bad) {
    g_pc_keep_bad_win++;
    g_pc_tot_keep_bad++;
    if (g_pc_details < 40) {
      g_pc_details++;
      Log(g_cache_log,
          "PATCH-KEEP frame %lu: replayed root %08lX: its cached nodes do not "
          "cover its work this frame\n",
          g_frame_no, keep_root);
    }
  }
  if (miss_new) {
    g_pc_miss_new_win += miss_new;
    g_pc_tot_miss_new += miss_new;
  }
  if (miss_watch) {
    g_pc_miss_watch_win += miss_watch;
    g_pc_tot_miss_watch += miss_watch;
  }
  if (cover_bad) {
    g_pc_cover_bad_win++;
    g_pc_tot_cover_bad++;
  } else if (g_rel_build->valid && g_pc_rel.valid) {
    const RelTable* t = g_rel_build;
    DWORD missing = 0, matched = 0;
    for (DWORD h = 0; h < kRelSize; h++) {
      if (t->gen[h] != t->cur_gen) continue;
      DWORD k = t->key[h];
      BYTE pf = PcRelGet(k);
      if (pf) matched++;
      if (t->flag[h] & ~pf) {
        if (!missing && g_pc_details < 40) {
          g_pc_details++;
          Log(g_cache_log,
              "PATCH-REL frame %lu: relevant entry %08lX flags %u in the full "
              "walk's set, %u in the patched set; its root %08lX (%s)\n",
              g_frame_no, k, static_cast<unsigned>(t->flag[h]),
              static_cast<unsigned>(pf), PsRootOf(k), PcKind(PsRootOf(k)));
        }
        missing++;
      }
    }
    if (missing) {
      g_pc_rel_bad_win++;
      g_pc_tot_rel_bad++;
      g_pc_tot_rel_keys += missing;
    }
    g_pc_tot_rel_extra += g_pc_rel.count - matched;
  } else {
    g_pc_tot_rel_skip++;
  }
  for (size_t i = 0; i < newmiss.size(); i++) {  // watch from now on
    if (g_pc_watch.size() >= kPcWatchMax) break;
    std::vector<DWORD>::iterator it =
        std::lower_bound(g_pc_watch.begin(), g_pc_watch.end(), newmiss[i]);
    if (it != g_pc_watch.end() && *it == newmiss[i]) continue;
    g_pc_watch.insert(it, newmiss[i]);
    Log(g_cache_log, "PATCH-WATCH frame %lu: root %08lX now watched (%lu)\n",
        g_frame_no, newmiss[i], static_cast<unsigned long>(g_pc_watch.size()));
  }
}

// After the full walk of a rebuild frame, before RebuildCache: the prediction
// against what actually did work (g_frame_roots / g_actual), with the old cache
// (g_croots / g_cache) for the roots no change touched.
static void PsCompare(void) {
  g_ps_armed = false;
  g_ps_time_roots = false;  // v1.19.30: the walk is over
  if (g_resume_idx >= 0 || g_walk_dirty_new) {  // changed during the walk
    g_ps_walkchg_win++;
    g_ps_tot_walkchg++;
    return;
  }
  g_ps_compared = true;
  g_ps_cmp_win++;
  g_ps_tot_cmp++;
  PcBuild();  // v1.19.31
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
      PsMissingDetail(L);  // v1.19.30: every one, own line budget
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
  // v1.19.29: the same check with the incremental order.
  bool order3 = false;
  j = 0;
  for (size_t q = 0; q < g_frame_roots.size() && !order3; q++) {
    const RootRec& L = g_frame_roots[q];
    if (L.e <= L.b) continue;
    while (j < g_ps3_order.size() && g_ps3_order[j] != L.root) j++;
    if (j == g_ps3_order.size())
      order3 = true;
    else
      j++;
  }
  if (order3) {
    g_ps3_order_win++;
    g_ps3_tot_order++;
  }
  if (!(bad_keep || bad_rewalk || missing || order3)) {
    g_ps3_exact_win++;
    g_ps3_tot_exact++;
  }
  // v1.19.30: remember which roots were in the cache, for PATCH-MISSING.
  for (size_t i = 0; i < g_croots.size(); i++)
    PsLastPut(g_croots[i].root, g_frame_no);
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
      "the scenes %I64u, frames with touched roots in no list %I64u. Without "
      "reading the lists (v1.19.29): exact %I64u, roots with work not in the "
      "predicted order %I64u; same order as the lists %I64u, fell back to the "
      "lists %I64u, list membership different from the lists %I64u, sorted "
      "lists read %I64u, frames with a touched root in an unknown list "
      "%I64u. Roots that did work but were neither touched nor cached "
      "(v1.19.30): %I64u. Patched-cache builder (v1.19.31): frames %I64u, "
      "not built %I64u; would miss work %I64u (roots not walked or cached "
      "%I64u, replayed root not covering its work %I64u); missed only without "
      "the watch list %I64u (roots watched %lu); relevant set incomplete "
      "%I64u (entries %I64u), not compared %I64u; extra entries %I64u\n",
      secs, g_ps_tot_rebuild, g_ps_tot_cmp, g_ps_tot_exact, g_ps_tot_unloc,
      g_ps_tot_force, g_ps_tot_walkchg, g_ps_tot_over, g_ps_tot_fault,
      g_ps_tot_bad_keep, g_ps_tot_bad_rewalk, g_ps_tot_missing, g_ps_tot_extra,
      g_ps_tot_order, g_ps_tot_newpos, g_ps_tot_newpos_unknown, g_ps_tot_lost,
      g_ps2_tot_exact, g_ps2_tot_order, g_ps2_tot_list0, g_ps2_tot_unlisted,
      g_ps3_tot_exact, g_ps3_tot_order, g_ps3_tot_agree, g_ps3_tot_fallback,
      g_ps3_tot_member_bad, g_ps3_tot_sorted, g_ps3_tot_unknown,
      g_ps_tot_missing_roots, g_pc_tot_frames, g_pc_tot_skip,
      g_pc_tot_cover_bad, g_pc_tot_miss_new, g_pc_tot_keep_bad,
      g_pc_tot_miss_watch, static_cast<unsigned long>(g_pc_watch.size()),
      g_pc_tot_rel_bad, g_pc_tot_rel_keys, g_pc_tot_rel_skip,
      g_pc_tot_rel_extra);
}
