// X3Perf - src/collision.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Collision pass: object counts, per-pass copy and compact
// records, trusted-order skipping (SkipFrom), pair prediction, order and shadow
// checks, the pair-start and generic-path hooks. Not a standalone file: it
// relies on the declarations of the files included before it.

// v1.13: collision pass measurement (0x45DC90) and D3DX import counts
constexpr DWORD kAddrCollide = 0x0045DC90;
constexpr DWORD kSiteCollideCall = 0x0043AF6F;
constexpr DWORD kAddrPairNext = 0x0045E9D0;
static const BYTE kSigCollide[12] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0,
                                     0x83, 0xEC, 0x74, 0x8B, 0x55, 0x08};
static const BYTE kSigPairnext[13] = {0x8B, 0x74, 0x24, 0x3C, 0x83, 0x3E, 0x00,
                                      0x89, 0x74, 0x24, 0x14, 0x0F, 0x85};
static int g_collide_measure = 1, g_d3dx_count = 1;
static bool g_col_ok;
static DWORD g_back_pair = 0x0045E9D7;
static DWORD g_col_pairs;  // game thread only
static DWORD g_col_calls_win, g_col_pairs_win, g_col_obj_samples, g_col_obj_sum,
    g_col_obj_max, g_col_call_no;
static double g_col_ms_sum, g_col_ms_max;
static DWORD g_col_class_max[32];  // per 10 s (collide log)
static ULONGLONG g_col_last_log;
static FILE* g_col_log;
typedef void(__stdcall* CollideFn)(DWORD);
// Counts the objects in the collision pass's 32 lists (and keeps each list's
// maximum for the 10 s collide log). SEH-guarded; returns 0 if a list cannot be
// read.
static DWORD CountColObjects(DWORD obj) {
  DWORD total = 0;
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000) {
        k++;
        n = GameDword(n);
      }
      total += k;
      if (k > g_col_class_max[c]) g_col_class_max[c] = k;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return 0;
  }
  return total;
}
// v1.14: shadow pair filter
constexpr DWORD kAddrPairStart = 0x0045DE54;
constexpr DWORD kAddrGenPass = 0x0045D250;
static const BYTE kSigPairstart[11] = {0xF7, 0x46, 0x40, 0x04, 0x04, 0x20,
                                       0x08, 0x8B, 0x56, 0x04, 0x8B};
static const BYTE kSigGenpass[7] = {0x55, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x10};
static DWORD g_back_pair_start = 0x0045DE5B, g_back_gen_pass = 0x0045D257;
static int g_col_shadow_every = 8;
static BYTE g_col_shadow_on, g_cur_pred_reject;
static DWORD g_col_model_unsafe_win,
    g_col_gen_pass_win;  // touched from the asm stubs
static DWORD g_sp_pairs_win, g_sp_geo_win, g_sp_flag_win, g_sp_no_pred_win,
    g_sp_stale_unsafe_win, g_sp_stale_diff_win, g_sp_unknown_win,
    g_sp_calls_win;
static double g_sp_ms_sum;
static ULONGLONG g_tot_model_unsafe, g_tot_stale_unsafe;
struct ColSnap {
  DWORD obj;
  int x, y, z, r;
  WORD type, sub;
  DWORD f40, f44;
};
constexpr int kColSnapBits = 14;
constexpr unsigned kColSnapSize = 1u << kColSnapBits;
static ColSnap g_snap[kColSnapSize],
    g_snap1[kColSnapSize];  // v1.14.1: g_snap1 = copy with the refresh rule
static DWORD g_snap_gen[kColSnapSize], g_snap_gen1[kColSnapSize],
    g_snap_cur_gen;
static DWORD g_touch_gen[kColSnapSize],
    g_touch_key[kColSnapSize];  // v1.14.1: objects in a non-reject pair this
                                // pass
static DWORD g_last_a, g_last_b;
static bool g_last_refresh;
static DWORD g_sp_unsafe1_win, g_sp_details;
static ULONGLONG g_tot_unsafe1;
static inline DWORD SnapHash(DWORD o) {
  return ((o >> 3) * 2654435761u) >> (32 - kColSnapBits);
}
// Snapshot table lookup by object address (generation-tagged open addressing).
static const ColSnap* SnapFindIn(const ColSnap* tab, const DWORD* gen,
                                 DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (gen[h] != g_snap_cur_gen) return NULL;
    if (tab[h].obj == o) return &tab[h];
    h = (h + 1) & (kColSnapSize - 1);
  }
  return NULL;
}
static const ColSnap* SnapFind(DWORD o) {
  return SnapFindIn(g_snap, g_snap_gen, o);
}
// Snapshot table insert / overwrite for one object's values.
static void SnapPutIn(ColSnap* tab, DWORD* gen, const ColSnap& v) {
  DWORD h = SnapHash(v.obj);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (gen[h] != g_snap_cur_gen) {
      gen[h] = g_snap_cur_gen;
      tab[h] = v;
      return;
    }
    if (tab[h].obj == v.obj) {
      tab[h] = v;
      return;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Marks an object as part of a non-reject pair earlier in this pass
// (stale-report details).
static void TouchMark(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_touch_gen[h] != g_snap_cur_gen) {
      g_touch_gen[h] = g_snap_cur_gen;
      g_touch_key[h] = o;
      return;
    }
    if (g_touch_key[h] == o) return;
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Was the object part of a non-reject pair earlier in this pass?
static bool Touched(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_touch_gen[h] != g_snap_cur_gen) return false;
    if (g_touch_key[h] == o) return true;
    h = (h + 1) & (kColSnapSize - 1);
  }
  return false;
}
static bool ReadObj(DWORD o, ColSnap* s)  // live values (SEH-guarded)
{
  __try {
    s->obj = o;
    s->f40 = GameDword(o + 0x40);
    s->f44 = GameDword(o + 0x44);
    s->type = *reinterpret_cast<volatile WORD*>(o + 0x48);
    s->sub = *reinterpret_cast<volatile WORD*>(o + 0x4A);
    s->r = static_cast<int>(GameDword(o + 0xA4));
    // v1.14.2: positions are read even for flagged objects. 1.14 / 1.14.1 set
    // them to 0, but the game keeps testing an outer object that was destroyed
    // earlier in the same pass (after a handler it only leaves the current
    // class list, 0x45E0E2 -> 0x45E9E1), reading its real position; the zeros
    // made those pairs look "changed" (all 11 1.14.1 stale reports).
    DWORD p = GameDword(o + 0x70);
    s->x = static_cast<int>(GameDword(p + 0x30));
    s->y = static_cast<int>(GameDword(p + 0x34));
    s->z = static_cast<int>(GameDword(p + 0x38));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}
static void SnapPut(const ColSnap& v) {
  SnapPutIn(g_snap, g_snap_gen, v);
  SnapPutIn(g_snap1, g_snap_gen1, v);
}
// Shadow passes: copies flags, type, radius and position of every object in the
// 32 lists at the start of the pass, so predictions from the copy can be
// compared with live values.
static void SnapTake(DWORD obj) {
  g_snap_cur_gen++;
  g_last_refresh = false;
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000 && k < kColSnapSize / 2) {
        ColSnap v;
        if (ReadObj(n, &v)) SnapPut(v);
        k++;
        n = GameDword(n);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
}
// v1.15: compact per-list copy for skipping
struct ColRec {
  ColSnap v;
};
static std::vector<ColSnap> g_arr[32];
static DWORD g_idx_key[kColSnapSize], g_idx_val[kColSnapSize],
    g_idx_gen[kColSnapSize];  // obj -> (list << 24) | index
static int g_col_mode = 2;    // 0 off, 1 shadow, 2 on
static int g_col_ab_secs =
    0;  // v1.15.2: automatic on <-> off period (0 = never)
static int g_col_skip_min =
    500;  // v1.15.3: skip only when the last object count was at least this
static DWORD
    g_col_last_objs;  // v1.15.3: last known number of objects in the 32 lists
static BYTE g_col_skip_on;
static DWORD g_back_loop_end = 0x0045E9E1;
// State of the skip pass (SkipFrom, SkipFromLive and their helpers), kept in
// one 64-byte-aligned block. 1.19.7: before this the fields were separate
// globals, and link-time code generation (1.19.6) scattered them from 10 cache
// lines over 25, next to unrelated data; battles got slower. Grouping them
// makes the layout independent of how the compiler and linker order globals.
// The fields SkipFrom reads on every call come first.
struct alignas(64) SkipState {
  // Current hand-off and outer object (v1.17.1).
  DWORD hand_list = 0xFFFFFFFF;  // last handed position: copy list
  DWORD hand_idx;                // last handed position: index
  DWORD tab;                     // list header table of the copied pass
  DWORD outer_obj, outer_list, outer_idx;
  ColSnap* outer_rec;  // outer cache
  // Records to refresh (v1.17.1) and their positions (v1.17.3).
  ColSnap* ref_a;
  ColSnap* ref_b;
  DWORD ref_al, ref_aj, ref_bl, ref_bj;
  DWORD last_a, last_b;
  bool refresh;
  // Per-window counters (read by the frame window once a second).
  DWORD calls_win, skipped_win, handed_win, resync_win, live_win, end_win;
  DWORD trust_win, fallback_win, fall_prev_win, fall_tail_win, hash_win;
  double ms_sum;
  DWORD tail[32];  // list headers' tail-pred at the copy
  DWORD head[32];  // v1.17.1: first object of each copied list
};
static SkipState g_sk;
// Index from object address to its position in the per-pass copy (list << 24 |
// index).
static void IdxPut(DWORD o, DWORD v) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) {
      g_idx_gen[h] = g_snap_cur_gen;
      g_idx_key[h] = o;
      g_idx_val[h] = v;
      return;
    }
    if (g_idx_key[h] == o) {
      g_idx_val[h] = v;
      return;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
}
// Returns the copy record of an object, or NULL if the object was not in the
// copy.
static ColSnap* IdxFind(DWORD o) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) return NULL;
    if (g_idx_key[h] == o) {
      DWORD v = g_idx_val[h];
      return &g_arr[v >> 24][v & 0xFFFFFF];
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
  return NULL;
}
struct CRec {
  int x, y, z, r;
  DWORD kind;
};  // v1.17.3: kind bits 0-1: 0 type0, 1 special, 2 type7, 3 generic; bit 7:
    // rejected by flags
static std::vector<CRec> g_cmp[32];
static __forceinline void MakeCRec(const ColSnap& v, CRec* c) {
  c->x = v.x;
  c->y = v.y;
  c->z = v.z;
  c->r = v.r;
  DWORD k = v.type == 0                                          ? 0
            : (v.type == 4 || (v.type == 0x14 && v.sub == 0x5C)) ? 1
            : v.type == 7                                        ? 2
                                                                 : 3;
  // Same flag test as PredictPairI: such an object is rejected by flags
  // whatever its position.
  if ((v.f40 & 0x8200404) || (v.f44 & 0x20000)) k |= 0x80;
  c->kind = k;
}
static void ArrTake(DWORD obj)  // after SnapTake (same generation)
{
  for (int c = 0; c < 32; c++) g_arr[c].clear();
  __try {
    DWORD tab = GameDword(obj + 0x50);
    for (int c = 0; c < 32; c++) {
      DWORD n = GameDword(tab + c * 0xC), k = 0;
      while (n && GameDword(n) != 0 && k < 200000 && k < kColSnapSize / 2) {
        ColSnap v;
        if (ReadObj(n, &v)) {
          g_arr[c].push_back(v);
        }
        k++;
        n = GameDword(n);
      }
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  for (int c = 0; c < 32; c++) {
    g_cmp[c].resize(g_arr[c].size());
    for (size_t j = 0; j < g_arr[c].size(); j++) {
      IdxPut(g_arr[c][j].obj,
             (static_cast<DWORD>(c) << 24) | static_cast<DWORD>(j));
      MakeCRec(g_arr[c][j], &g_cmp[c][j]);
    }
  }
  g_sk.refresh = false;
}
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b);
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Re-reads one object's live values into its copy record (after the game
// handled its pair).
static void SkRefreshObj(DWORD o) {
  DWORD l, j;
  if (IdxFindPos(o, &l, &j) && l < 32) {
    ColSnap v;
    if (ReadObj(o, &v)) {
      g_arr[l][j] = v;
      MakeCRec(v, &g_cmp[l][j]);
    }
  }
}
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j) {
  DWORD h = SnapHash(o);
  for (DWORD i = 0; i < kColSnapSize; i++) {
    if (g_idx_gen[h] != g_snap_cur_gen) return false;
    if (g_idx_key[h] == o) {
      *list = g_idx_val[h] >> 24;
      *j = g_idx_val[h] & 0xFFFFFF;
      return true;
    }
    h = (h + 1) & (kColSnapSize - 1);
  }
  return false;
}
// Returns the first object, from cur on along the live list, whose pair with
// outer the game must look at; or the list's end marker (an object whose next
// pointer is 0).
static DWORD SkipFromLive(DWORD outer,
                          DWORD cur)  // v1.15.1 live walk (1.17: fallback)
{
  if (g_sk.refresh) {
    SkRefreshObj(g_sk.last_a);
    SkRefreshObj(g_sk.last_b);
    g_sk.refresh = false;
  }
  DWORD result = cur;
  __try {
    ColSnap la;
    const ColSnap* a = IdxFind(outer);
    if (!a) {
      if (!ReadObj(outer, &la)) goto handover;
      a = &la;
      g_sk.live_win++;
    }
    DWORD list = 0xFFFFFFFF, j = 0;
    if (!IdxFindPos(cur, &list, &j)) list = 0xFFFFFFFF;
    const ColSnap* base =
        list < 32 ? (g_arr[list].empty() ? NULL : &g_arr[list][0]) : NULL;
    DWORD size = list < 32 ? static_cast<DWORD>(g_arr[list].size()) : 0;
    const bool pf = g_has_sse != 0;
    if (pf && base)
      for (DWORD k = j + 1; k < j + 8 && k < size; k++)
        _mm_prefetch((const char*)base[k].obj, _MM_HINT_T0);
    DWORD skipped = 0;
    for (DWORD guard = 0; guard < 1000000; guard++) {
      DWORD nxt = GameDword(cur);
      if (nxt == 0) {
        g_sk.end_win++;
        g_sk.skipped_win += skipped;
        result = cur;
        return result;
      }  // end marker
      const ColSnap* bb;
      ColSnap lb;
      if (base && j < size && base[j].obj == cur) {
        bb = &base[j];
        if (pf && j + 8 < size)
          _mm_prefetch((const char*)base[j + 8].obj, _MM_HINT_T0);
      } else {
        DWORD l2, j2;
        if (IdxFindPos(cur, &l2, &j2)) {
          g_sk.resync_win++;
          list = l2;
          j = j2;
          base = g_arr[list].empty() ? NULL : &g_arr[list][0];
          size = static_cast<DWORD>(g_arr[list].size());
          bb = &base[j];
        } else {
          if (!ReadObj(cur, &lb)) {
            g_sk.skipped_win += skipped;
            result = cur;
            goto handover;
          }
          bb = &lb;
          g_sk.live_win++;
          base = NULL;
          size = 0;
        }
      }
      int pr = PredictPairI(*a, *bb);
      if (pr != 1 && pr != 2) {
        g_sk.skipped_win += skipped;
        result = cur;
        goto handover;
      }
      skipped++;
      cur = nxt;
      j++;
    }
    g_sk.skipped_win += skipped;
    result = cur;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    result = cur;
  }
handover:
  g_sk.handed_win++;
  g_sk.last_a = outer;
  g_sk.last_b = result;
  g_sk.refresh = true;
  g_sk.hand_list = 0xFFFFFFFF;
  return result;
}
// v1.17: trusted-order skipping (v1.17.1: cheaper hand-offs)
static void SkResetPass(void) {
  g_sk.outer_obj = 0;
  g_sk.outer_rec = NULL;
  g_sk.hand_list = 0xFFFFFFFF;
  g_sk.ref_a = g_sk.ref_b = NULL;
  for (int c = 0; c < 32; c++)
    g_sk.head[c] = g_arr[c].empty() ? 0 : g_arr[c][0].obj;
}
static __forceinline void ReadObjRaw(DWORD o,
                                     ColSnap* s)  // no SEH: caller holds one
{
  s->obj = o;
  s->f40 = GameDword(o + 0x40);
  s->f44 = GameDword(o + 0x44);
  s->type = *reinterpret_cast<volatile WORD*>(o + 0x48);
  s->sub = *reinterpret_cast<volatile WORD*>(o + 0x4A);
  s->r = static_cast<int>(GameDword(o + 0xA4));
  DWORD p = GameDword(o + 0x70);
  s->x = static_cast<int>(GameDword(p + 0x30));
  s->y = static_cast<int>(GameDword(p + 0x34));
  s->z = static_cast<int>(GameDword(p + 0x38));
}
// Trusted-order pair skipping (1.17): called at each pair start with the outer
// object and the game's current inner object. Scans the copy's compact records
// from cur and returns the first object whose pair the game must see, or the
// list's end marker. Before trusting the copy it checks that the handed
// object's live prev is the copy's previous object (and, at a list's end, that
// the header's tail is unchanged); otherwise falls back to SkipFromLive.
// Objects of the last handed pair are re-read first, since the game may have
// changed them.
static DWORD __cdecl SkipFrom(DWORD outer, DWORD cur) {
  DWORD result = cur;
  __try {
    if (g_sk.ref_a) {
      ReadObjRaw(g_sk.ref_a->obj, g_sk.ref_a);
      MakeCRec(*g_sk.ref_a, &g_cmp[g_sk.ref_al][g_sk.ref_aj]);
      g_sk.ref_a = NULL;
    }  // refresh the last handed pair
    if (g_sk.ref_b) {
      ReadObjRaw(g_sk.ref_b->obj, g_sk.ref_b);
      MakeCRec(*g_sk.ref_b, &g_cmp[g_sk.ref_bl][g_sk.ref_bj]);
      g_sk.ref_b = NULL;
    }
    if (g_sk.refresh) {
      g_sk.refresh = false;
      SkRefreshObj(g_sk.last_a);
      SkRefreshObj(g_sk.last_b);
    }  // after a live-walk hand-off
    if (!g_sk.tab) {
      g_sk.fallback_win++;
      return SkipFromLive(outer, cur);
    }
    // outer record (cached per outer)
    if (outer != g_sk.outer_obj) {
      g_sk.outer_obj = outer;
      g_sk.outer_rec = NULL;
      DWORD lo, jo;
      if (IdxFindPos(outer, &lo, &jo) && lo < 32) {
        g_sk.outer_list = lo;
        g_sk.outer_idx = jo;
        g_sk.outer_rec = &g_arr[lo][jo];
      } else
        g_sk.hash_win++;
    }
    if (!g_sk.outer_rec) {
      g_sk.fallback_win++;
      g_sk.outer_obj = 0;
      return SkipFromLive(outer, cur);
    }
    const ColSnap* a = g_sk.outer_rec;
    // position of cur in the copy: successor of the last handed object, a list
    // head, the outer's successor, else hash
    DWORD list = 0xFFFFFFFF, j = 0;
    if (g_sk.hand_list < 32 &&
        g_sk.hand_idx + 1 < g_arr[g_sk.hand_list].size() &&
        g_arr[g_sk.hand_list][g_sk.hand_idx + 1].obj == cur) {
      list = g_sk.hand_list;
      j = g_sk.hand_idx + 1;
    } else if (g_sk.outer_idx + 1 < g_arr[g_sk.outer_list].size() &&
               g_arr[g_sk.outer_list][g_sk.outer_idx + 1].obj == cur) {
      list = g_sk.outer_list;
      j = g_sk.outer_idx + 1;
    } else {
      for (DWORD c = 0; c < 32; c++)
        if (g_sk.head[c] == cur) {
          list = c;
          j = 0;
          break;
        }
      if (list >= 32) {
        g_sk.hash_win++;
        if (!IdxFindPos(cur, &list, &j) || list >= 32) {
          g_sk.fallback_win++;
          return SkipFromLive(outer, cur);
        }
      }
    }
    const ColSnap* base = &g_arr[list][0];
    const CRec* cb = &g_cmp[list][0];  // v1.17.3 compact scan
    const DWORD size = static_cast<DWORD>(g_arr[list].size());
    const int ax_ = a->x, ay_ = a->y, az_ = a->z, ar_ = a->r;
    const DWORD ak = a->type == 0                                            ? 0
                     : (a->type == 4 || (a->type == 0x14 && a->sub == 0x5C)) ? 1
                     : a->type == 7                                          ? 2
                                    : 3;
    for (DWORD k = j; k < size; k++) {
      const CRec& b = cb[k];
      if (b.kind & 0x80) continue;  // rejected by flags
      const int dx = static_cast<int>(static_cast<DWORD>(b.x) -
                                      static_cast<DWORD>(ax_)),
                dy = static_cast<int>(static_cast<DWORD>(b.y) -
                                      static_cast<DWORD>(ay_)),
                dz = static_cast<int>(static_cast<DWORD>(b.z) -
                                      static_cast<DWORD>(az_));
      if (dx == static_cast<int>(0x80000000) ||
          dy == static_cast<int>(0x80000000) ||
          dz == static_cast<int>(0x80000000))
        goto not_certain;
      {
        const int adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy,
                  adz = dz < 0 ? -dz : dz;
        const int rsum =
            static_cast<int>(static_cast<DWORD>(ar_) + static_cast<DWORD>(b.r));
        const DWORD bk = b.kind & 3;
        if (ak == 0 || bk == 0) {
          if (adx > rsum || ady > rsum || adz > rsum) continue;
          goto not_certain;
        }
        if (ak == 1 || bk == 1) goto not_certain;
        if (rsum < 0 || rsum >= (1 << 28)) goto not_certain;
        if (ak == 2 || bk == 2) {
          const int t7 = 3 * rsum + 250000;
          if (adx > t7 || ady > t7 || adz > t7) continue;
          goto not_certain;
        }
        int m = adx > ady ? adx : ady;
        if (adz > m) m = adz;
        if (m < (1 << 30) && m - (m >> 22) - 2 > rsum + (rsum >> 6) + 2)
          continue;
      }
    not_certain:
      if (k != j) {
        if (GameDword(base[k].obj + 4) != base[k - 1].obj) {
          g_sk.fall_prev_win++;
          g_sk.fallback_win++;
          return SkipFromLive(outer, cur);
        }
        g_sk.trust_win += k - j;
        g_sk.skipped_win += k - j;
      }
      g_sk.handed_win++;
      g_sk.hand_list = list;
      g_sk.hand_idx = k;
      g_sk.ref_a = g_sk.outer_rec;
      g_sk.ref_b = &g_arr[list][k];
      g_sk.ref_al = g_sk.outer_list;
      g_sk.ref_aj = g_sk.outer_idx;
      g_sk.ref_bl = list;
      g_sk.ref_bj = k;
      return base[k].obj;
    }
    DWORD hdr = g_sk.tab + list * 0xC,
          end_marker = hdr + 4;  // end of the copy's list
    if (!size || GameDword(hdr + 8) != g_sk.tail[list] ||
        GameDword(base[size - 1].obj) != end_marker) {
      g_sk.fall_tail_win++;
      g_sk.fallback_win++;
      return SkipFromLive(outer, cur);
    }
    g_sk.trust_win += size - j;
    g_sk.skipped_win += size - j;
    g_sk.end_win++;
    return end_marker;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    result = cur;
    g_sk.outer_obj = 0;
    g_sk.ref_a = g_sk.ref_b = NULL;
  }
  g_sk.handed_win++;
  g_sk.last_a = outer;
  g_sk.last_b = result;
  g_sk.refresh = true;
  return result;
}
static __forceinline int Abs32(
    int a, int b, bool* edge)  // the game's |a-b| on 32-bit wrapped values
{
  int d = static_cast<int>(static_cast<DWORD>(a) - static_cast<DWORD>(b));
  if (d == static_cast<int>(0x80000000)) {
    *edge = true;
    return d;
  }
  return d < 0 ? -d : d;
}
// 1 = certainly a plain reject (geometry), 2 = rejected by flags, 0 = not
// certain, -1 = no prediction (special types)
static __forceinline int PredictPairI(const ColSnap& a, const ColSnap& b) {
  // Flags the game checks on the inner object before any geometry: 0x8200404 in
  // +0x40 or 0x20000 in +0x44 means the pair is never tested (the game's own
  // test at 0x45DE54).
  if ((b.f40 & 0x8200404) || (b.f44 & 0x20000)) return 2;
  int rsum =
      static_cast<int>(static_cast<DWORD>(a.r) + static_cast<DWORD>(b.r));
  bool edge = false;
  int ax = Abs32(b.x, a.x, &edge), ay = Abs32(b.y, a.y, &edge),
      az = Abs32(b.z, a.z, &edge);
  if (edge) return 0;
  int m = ax > ay ? ax : ay;
  if (az > m) m = az;
  if (a.type == 0 || b.type == 0)
    return (ax > rsum || ay > rsum || az > rsum) ? 1 : 0;
  if (a.type == 4 || b.type == 4) return -1;
  if ((a.type == 0x14 && a.sub == 0x5C) || (b.type == 0x14 && b.sub == 0x5C))
    return -1;
  if (a.type == 7 || b.type == 7) {
    int t7 = static_cast<int>(static_cast<DWORD>(
        (static_cast<__int64>(rsum) * 0x30000 + 0x8000) >> 16));
    t7 = static_cast<int>(static_cast<DWORD>(t7) + 0x3D090);
    return (ax > t7 || ay > t7 || az > t7) ? 1 : 0;
  }
  if (m >= (1 << 30)) return 0;  // keep clear of the float-to-int overflow
  int t = static_cast<int>(static_cast<DWORD>(
      (static_cast<__int64>(rsum) * 0x1028F + 0x8000) >> 16));
  __int64 low = static_cast<__int64>(m) - (m >> 22) -
                2;  // a safe lower bound for the game's distance
  return low > static_cast<__int64>(t) ? 1 : 0;
}
static int PredictPair(const ColSnap& a, const ColSnap& b) {
  return PredictPairI(a, b);
}
// Writes a detailed line for a shadow disagreement between the copy and live
// values.
static void LogStale(const char* kind, const ColSnap& sa, const ColSnap& sb,
                     const ColSnap& la, const ColSnap& lb, int ps, int pl) {
  if (!g_col_log || g_sp_details >= 120) return;
  g_sp_details++;
  for (int k = 0; k < 2; k++) {
    const ColSnap& s = k ? sb : sa;
    const ColSnap& l = k ? lb : la;
    bool moved = s.x != l.x || s.y != l.y || s.z != l.z,
         other =
             s.r != l.r || s.f40 != l.f40 || s.f44 != l.f44 || s.type != l.type;
    fprintf(g_col_log,
            "%s frame %lu pred copy %d live %d %s obj %08lX type %u sub %u r "
            "%d->%d f40 %08lX->%08lX f44 %08lX->%08lX pos %d,%d,%d -> %d,%d,%d "
            "(d %d,%d,%d)%s%s%s\n",
            kind, g_frame_no, ps, pl, k ? "inner" : "outer", l.obj, l.type,
            l.sub, s.r, l.r, s.f40, l.f40, s.f44, l.f44, s.x, s.y, s.z, l.x,
            l.y, l.z, l.x - s.x, l.y - s.y, l.z - s.z, moved ? " MOVED" : "",
            other ? " CHANGED" : "", Touched(l.obj) ? " touched-earlier" : "");
  }
  fflush(g_col_log);
}
// v1.16: order check (shadow passes; arrays from ArrTake at the pass start)
static DWORD g_oc_outer, g_oc_list, g_oc_next;
static bool g_oc_valid;
static DWORD g_col_tab;  // v1.16.1: list header table of the current pass
static DWORD g_copy_head[32],
    g_copy_tail[32];  // v1.16.1: headers when the copy was taken
static DWORD g_oc_loops_win, g_oc_match_win, g_oc_new_tail_win,
    g_oc_new_mid_win, g_oc_ahead_win, g_oc_behind_win, g_oc_other_win,
    g_oc_start_miss_win;
static DWORD g_oc_details, g_oc_pair_no;
static ULONGLONG g_tot_oc_mismatch;
static bool IdxFindPos(DWORD o, DWORD* list, DWORD* j);
// Writes one ORDER detail line (order shadow, 1.16): the expected and actual
// position of the inner object, its neighbours and the list header now and at
// copy time. Per-kind line limits.
static void OcLog(const char* kind, DWORD list, DWORD exp_idx, DWORD got_idx,
                  DWORD size, DWORD outer, DWORD inner) {
  static DWORD tail_lines;  // v1.16.2: per-kind limits
  if (!g_col_log) return;
  if (kind[0] == 'N' && kind[4] == 'A') {
    if (tail_lines >= 20) return;
    tail_lines++;
  }  // "NEW-AT-TAIL"
  else {
    if (g_oc_details >= 150) return;
    g_oc_details++;
  }
  DWORD lo = 99, jo = 0;
  if (!IdxFindPos(outer, &lo, &jo)) {
    lo = 99;
    jo = 0;
  }
  DWORD prv = 0, nxt = 0, head = 0, tail = 0;
  __try {
    prv = GameDword(inner + 4);
    nxt = GameDword(inner);
    if (list < 32 && g_col_tab) {
      head = GameDword(g_col_tab + list * 0xC);
      tail = GameDword(g_col_tab + list * 0xC + 8);
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
  }
  DWORD lp = 99, jp = 0, ln = 99, jn = 0;
  if (!IdxFindPos(prv, &lp, &jp)) {
    lp = 99;
    jp = 0;
  }
  if (!IdxFindPos(nxt, &ln, &jn)) {
    ln = 99;
    jn = 0;
  }
  DWORD end_marker = list < 32 && g_col_tab ? g_col_tab + list * 0xC + 4 : 0;
  fprintf(
      g_col_log,
      "ORDER %s frame %lu pair %lu list %lu expected %lu got %ld size %lu | "
      "outer %08lX (list %lu idx %lu) inner %08lX"
      " | inner.prev %08lX (list %lu idx %lu)%s inner.next %08lX (list %lu idx "
      "%lu)%s"
      " | header now head %08lX tail %08lX, at copy head %08lX tail %08lX\n",
      kind, g_frame_no, g_oc_pair_no, list, exp_idx, static_cast<long>(got_idx),
      size, outer, lo, jo, inner, prv, lp, jp,
      (list < 32 && prv == g_col_tab + list * 0xC) ? " (=header)" : "", nxt, ln,
      jn, nxt == end_marker ? " (=end)" : "", head, tail,
      list < 32 ? g_copy_head[list] : 0, list < 32 ? g_copy_tail[list] : 0);
  fflush(g_col_log);
}
// Order shadow (1.16): is the game on the object the copy's order predicts?
// Classifies every pair as match, new at tail, new in the middle, skipped
// ahead, backwards or other list. This is the evidence (~3.1 billion checks)
// behind trusting the order in SkipFrom.
static void OrderCheck(DWORD outer, DWORD inner) {
  g_oc_pair_no++;
  DWORD li = 0, ji = 0, lo = 0, jo = 0;
  bool known = IdxFindPos(inner, &li, &ji);
  bool oknown = IdxFindPos(outer, &lo, &jo);
  bool new_loop =
      !g_oc_valid || outer != g_oc_outer || (known && li != g_oc_list);
  DWORD exp_list, exp_idx;
  if (new_loop) {
    g_oc_loops_win++;
    if (!known) {
      g_oc_new_mid_win++;
      g_tot_oc_mismatch++;
      OcLog("LOOP-START-NOT-IN-COPY", 99, 0, 0xFFFFFFFF, 0, outer, inner);
      g_oc_valid = false;
      g_oc_outer = outer;
      return;
    }
    exp_list = li;
    exp_idx = (oknown && lo == li) ? jo + 1 : 0;
    if (ji != exp_idx) {
      g_oc_start_miss_win++;
      g_tot_oc_mismatch++;
      OcLog("LOOP-START", li, exp_idx, ji, static_cast<DWORD>(g_arr[li].size()),
            outer, inner);
    } else
      g_oc_match_win++;
    g_oc_outer = outer;
    g_oc_list = li;
    g_oc_next = ji + 1;
    g_oc_valid = true;
    return;
  }
  exp_list = g_oc_list;
  exp_idx = g_oc_next;
  DWORD size = exp_list < 32 ? static_cast<DWORD>(g_arr[exp_list].size()) : 0;
  if (!known) {
    if (exp_idx >= size) {
      g_oc_new_tail_win++;
      OcLog("NEW-AT-TAIL", exp_list, exp_idx, 0xFFFFFFFF, size, outer, inner);
    } else {
      g_oc_new_mid_win++;
      OcLog("NEW-IN-MIDDLE", exp_list, exp_idx, 0xFFFFFFFF, size, outer, inner);
    }
    g_tot_oc_mismatch++;
    return;  // expected position unchanged
  }
  if (li != exp_list) {
    g_oc_other_win++;
    g_tot_oc_mismatch++;
    OcLog("OTHER-LIST", exp_list, exp_idx, ji, size, outer, inner);
  } else if (ji == exp_idx)
    g_oc_match_win++;
  else if (ji > exp_idx) {
    g_oc_ahead_win++;
    g_tot_oc_mismatch++;
    OcLog("SKIPPED-COPY-OBJECTS", li, exp_idx, ji, size, outer, inner);
  } else {
    g_oc_behind_win++;
    g_tot_oc_mismatch++;
    OcLog("BACKWARDS", li, exp_idx, ji, size, outer, inner);
  }
  g_oc_outer = outer;
  g_oc_list = li;
  g_oc_next = ji + 1;
  g_oc_valid = true;
}
// Shadow pass, per pair: predicts the pair from live values and from both
// copies (plain and refreshed) and counts any case where a copy says "reject"
// while live values say the game may act (snap_unsafe / refresh unsafe). Also
// runs the order check.
static void __cdecl ColPairShadow(DWORD outer, DWORD inner) {
  if (g_last_refresh) {  // v1.14.1 rule: re-read both objects of the last
                         // non-reject pair
    ColSnap v;
    if (ReadObj(g_last_a, &v)) SnapPutIn(g_snap1, g_snap_gen1, v);
    if (ReadObj(g_last_b, &v)) SnapPutIn(g_snap1, g_snap_gen1, v);
    g_last_refresh = false;
  }
  OrderCheck(outer, inner);
  g_sp_pairs_win++;
  ColSnap la, lb;
  if (!ReadObj(outer, &la) || !ReadObj(inner, &lb)) {
    g_cur_pred_reject = 0;
    g_sp_no_pred_win++;
    return;
  }
  int pl = PredictPair(la, lb);
  g_cur_pred_reject = pl == 1;
  if (pl == 1)
    g_sp_geo_win++;
  else if (pl == 2)
    g_sp_flag_win++;
  else if (pl < 0)
    g_sp_no_pred_win++;
  if (pl == 0 || pl < 0) {
    g_last_a = outer;
    g_last_b = inner;
    g_last_refresh = true;
    TouchMark(outer);
    TouchMark(inner);
  }
  const ColSnap* sa = SnapFind(outer);
  const ColSnap* sb = SnapFind(inner);
  if (!sa || !sb) {
    g_sp_unknown_win++;
    return;
  }
  int ps = PredictPair(*sa, *sb);
  if ((ps == 1 || ps == 2) && pl != 1 && pl != 2) {
    g_sp_stale_unsafe_win++;
    g_tot_stale_unsafe++;
    if (g_sp_details < 40) LogStale("STALE-START", *sa, *sb, la, lb, ps, pl);
  }
  if (ps != pl) g_sp_stale_diff_win++;
  const ColSnap* ta = SnapFindIn(g_snap1, g_snap_gen1, outer);
  const ColSnap* tb = SnapFindIn(g_snap1, g_snap_gen1, inner);
  if (ta && tb) {
    int p1 = PredictPair(*ta, *tb);
    if ((p1 == 1 || p1 == 2) && pl != 1 && pl != 2) {
      g_sp_unsafe1_win++;
      g_tot_unsafe1++;
      LogStale("STALE-REFRESHED", *ta, *tb, la, lb, p1, pl);
    }
  }
}
// HOOK CONTRACT  0x45DE54 (start of each pair in the collision loop), entered
// by a jmp.
//   In: EBX = outer object, ESI = inner object, [esp+14h] = the loop's current
//   inner. Skip pass: SkipFrom picks the next pair the game must see; ESI and
//   [esp+14h] are set to it, or execution continues at the loop end 0x45E9E1 if
//   it is the list's end marker. Shadow pass: ColPairShadow checks the pair
//   (pushad / popad). Plain: nothing. In all cases the displaced "test
//   [esi+40h],0x8200404" is re-executed and the game continues at its own next
//   instruction (g_back_pair_start) with EAX / ECX / EDX preserved.
// clang-format off
__declspec(naked) static void Hook_PairStart(void)   // 0x45DE54: each pair (EBX outer, ESI inner)
{
    __asm {
        cmp  byte ptr [g_col_skip_on], 0
        jne  skip
        cmp  byte ptr [g_col_shadow_on], 0
        je   plain
        pushad
        push esi
        push ebx
        call ColPairShadow
        add  esp, 8
        popad
    plain:
        test dword ptr [esi + 0x40], 0x8200404
        jmp  dword ptr [g_back_pair_start]
    skip:
        push eax
        push ecx
        push edx
        push esi
        push ebx
        call SkipFrom
        add  esp, 8
        mov  esi, eax
        pop  edx
        pop  ecx
        pop  eax
        mov  dword ptr [esp + 0x14], esi
        cmp  dword ptr [esi], 0
        je   endlist
        test dword ptr [esi + 0x40], 0x8200404
        jmp  dword ptr [g_back_pair_start]
    endlist:
        jmp  dword ptr [g_back_loop_end]
    }
}
// clang-format on
// HOOK CONTRACT  0x45D250 (generic accept path of the pair test), entered by a
// jmp.
//   Counts calls; in a shadow pass, a call for a pair we predicted as a certain
//   reject counts as model_unsafe. Re-executes the displaced prologue (push ebp
//   / push esi / push edi / mov edi,[esp+10h]) and continues in the game's
//   code.
// clang-format off
__declspec(naked) static void Hook_GenPass(void)     // 0x45D250: generic accept path
{
    __asm {
        inc  dword ptr [g_col_gen_pass_win]
        cmp  byte ptr [g_col_shadow_on], 0
        je   plain
        cmp  byte ptr [g_cur_pred_reject], 0
        je   plain
        inc  dword ptr [g_col_model_unsafe_win]
    plain:
        push ebp
        push esi
        push edi
        mov  edi, dword ptr [esp + 0x10]
        jmp  dword ptr [g_back_gen_pass]
    }
}
// clang-format on
