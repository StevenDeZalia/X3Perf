// X3Perf - src/walk.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Calling into the game (VisitSelf), the relevant set and filters,
// the pending "seen" check, the iterative walker (REPLACEMENT / COMPARE),
// resume and stack checks, node prefetch. Not a standalone file: it relies on
// the declarations of the files included before it.

// ---------------------------------------------------------------------------
// v1.2: calling into the game
// ---------------------------------------------------------------------------
// Reads a 32-bit value from game memory. volatile: the game may change it at
// any time, so every read really happens (same as the former GameDword()
// macro). Callers that can meet a bad pointer hold an SEH frame (__try).
static __forceinline volatile DWORD& GameDword(DWORD a) {
  return *reinterpret_cast<volatile DWORD*>(a);
}

// True if scene node n does animation work this frame: it has a cut (+0x258)
// and is not paused (flag 0x200 in +0x1F4), or it is forced active (flag
// 0x1000). Same test as the game's.
static inline bool IsActive(DWORD n) {
  DWORD flags = GameDword(n + 0x1F4);
  return (GameDword(n + 0x258) != 0 && !(flags & 0x200)) || (flags & 0x1000);
}

// Self-only entry: the original prologue of 0x48FB50, byte-for-byte in effect,
// then a jump past the child loop to 0x48FB84. The original epilogue returns to
// our caller. ECX = node.
// clang-format off
__declspec(naked) static void VisitSelf(void)
{
    __asm {
        push 0xFFFFFFFF
        mov  eax, dword ptr fs:[0]
        push 0x005304D0
        push eax
        mov  dword ptr fs:[0], esp
        sub  esp, 0x20
        push ebx
        push ebp
        push esi
        mov  ebp, ecx
        mov  esi, [ebp + 0x0C]
        push edi
        push 0x0048FB84
        ret
    }
}
// clang-format on

// Runs the game's own per-node work for one node (no children): VisitSelf with
// ECX = node.
__declspec(noinline) static void CallSelf(DWORD node) {
  // clang-format off
    __asm {
        mov  ecx, node
        call VisitSelf
    }
  // clang-format on
}

// Runs the game's complete original visit (node and its whole subtree) via the
// trampoline. Used for subtrees deeper than our stack and in ORIGINAL / COMPARE
// modes.
__declspec(noinline) static void CallOriginal(DWORD node) {
  // clang-format off
    __asm {
        mov  ecx, node
        call dword ptr [g_tramp_visit]
    }
  // clang-format on
}

// ---------------------------------------------------------------------------
// v1.2: iterative walker, equivalent to the original recursion:
//   c = [n+0C]; while [c] != 0 { visit(c); c = [c] (read after visit) };
//   self(n)
// dry = true: no calls, record active nodes in pre-order (for COMPARE).
// ---------------------------------------------------------------------------
constexpr int kMaxDepth = 4096;
struct Frame {
  DWORD node;
  DWORD child;
};
static Frame g_stack[kMaxDepth];

// v1.6: census state (game main thread only)
static int g_census = 1;  // ini Census
static bool g_census_on;  // census runs this frame (REPLACEMENT only)
static bool
    g_frame_fallback;  // a depth fallback happened: frame not comparable
static std::vector<DWORD>
    g_actual;  // nodes that did work this frame, in visit order
static std::vector<DWORD> g_cache;  // simulated cached list
static bool g_cache_valid;
static FILE* g_cache_log;  // v1.7: declared here (used by StackCheck)
// v1.7.5: per-root cache and the cached walk
struct RootRec {
  DWORD root, b, e;
  bool rel;
  bool loose;
  BYTE list;
  DWORD scene;
};  // v1.9.8 loose; v1.9.9 list (1 loose, 2 scene+8, 3 scene+0x1C) and scene
static volatile LONG
    g_in_loose;  // v1.9.8: the driver's loose-list loop is running (our C loop)
static volatile LONG g_root_list;  // v1.9.9: list of the root being visited (0
                                   // unknown, 1 loose, 2 scene+8, 3 scene+0x1C)
static volatile DWORD g_root_scene;         // v1.9.9: its scene
static std::vector<RootRec> g_frame_roots;  // full frame: every root with work
                                            // or relevant at cache time
static std::vector<RootRec>
    g_croots;      // cache: roots with cached nodes, ranges into g_cache
struct KeyHint {   // v1.9 / v1.9.1: 64 bytes, one per cached node
  const int* rec;  // v1.9.1: ScenePose path record (0x58 bytes)
  const int* arr[3];
  int idx[3];           // key array and last index, channels 0-2
  const char* last[6];  // v1.9.1: last key of each of the 6 channels
  int pad[3];
};
static std::vector<KeyHint> g_hints;  // v1.9: parallel to g_cache
static bool g_diag_on;       // parent / stack diagnostics (CACHE-COMPARE only)
static bool g_frame_cached;  // this frame uses the cache
static bool g_cf_fallback;   // cached frame switched to full walking
static size_t g_c_root_idx;  // next expected cached root
static int g_allow_cache, g_safety_every = 120;
static bool g_cache_broken;  // safety check failed: cache off for the session
static DWORD g_cf_frames, g_cf_root_fallbacks, g_cf_resumes, g_cf_chain_fails,
    g_safety_checks, g_safety_fails;
static ULONGLONG g_tot_cf, g_tot_cf_fallbacks, g_tot_cf_resumes, g_tot_safety,
    g_tot_safety_fails;
static double g_cf_ms_sum, g_full_ms_sum;
static DWORD g_full_frames;
static volatile LONG g_force_dirty;
static bool g_safety_pending;  // safety frame was dirty: check on the next
                               // clean full frame
static DWORD g_cur_root;       // v1.7: root of the current top-level visit
static volatile LONG
    g_walk_dirty_new;  // v1.7: a hook said "dirty" while the walk ran
static long g_resume_idx =
    -1;  // v1.7: actual-list index where a cached walk would resume
static LONG
    g_stack_sample_at;  // v1.7: also check the stack at this active-node count
static DWORD g_cen_stack_checks,
    g_cen_stack_mismatches;  // v1.7 (per log window)
static ULONGLONG g_tot_stack_checks, g_tot_stack_mismatches;
static int g_stack_details;

// --- v1.7.1: "relevant" set = cached nodes (flag 1) and their ancestors (flag
// 2), built during every full walk from the walker's own stack (exact ancestors
// in walk order) into a second table, swapped in when the cache is rebuilt from
// that walk. ---
constexpr int kRelBits = 18;
constexpr unsigned kRelSize = 1u << kRelBits;
struct RelTable {
  DWORD key[kRelSize];
  DWORD gen[kRelSize];
  BYTE flag[kRelSize];
  DWORD cur_gen, count;
  bool valid;
};
static RelTable g_rel_a, g_rel_b;
static RelTable* g_rel = &g_rel_a;        // used by the hooks (matches g_cache)
static RelTable* g_rel_build = &g_rel_b;  // being built by this frame's walk
static bool g_rel_valid;
static DWORD g_rel_overflows;
static inline DWORD RelHash(DWORD k) {
  return ((k >> 3) * 2654435761u) >> (32 - kRelBits);
}
// Relevant-set lookup (open addressing, generation-tagged so clearing is O(1)).
// Returns the node's flags: 1 = cached node, 2 = ancestor of a cached node, 0 =
// not relevant.
static BYTE RelLookup(DWORD k) {
  RelTable* t = g_rel;
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return t->flag[h];
    h = (h + 1) & (kRelSize - 1);
  }
}
// Inserts key k with flags f into relevant table t (flags are OR-ed if
// present).
static bool RelInsert(RelTable* t, DWORD k, BYTE f)  // true if new
{
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) {
      t->gen[h] = t->cur_gen;
      t->key[h] = k;
      t->flag[h] = f;
      t->count++;
      return true;
    }
    if (t->key[h] == k) {
      t->flag[h] |= f;
      return false;
    }
    h = (h + 1) & (kRelSize - 1);
  }
}
// v1.8.1: bit filter over the relevant set (one bit per key, 2^20 bits = 128
// KB, fits the L2 cache). Bit clear = key certainly not in the set; bit set =
// maybe, do the real lookup. Double-buffered and swapped together with g_rel /
// g_rel_build.
constexpr int kFiltBits = 20;
constexpr unsigned kFiltWords = 1u << (kFiltBits - 5);
static DWORD g_filt_a[kFiltWords], g_filt_b[kFiltWords];
static DWORD* g_filt = g_filt_a;        // matches g_rel
static DWORD* g_filt_build = g_filt_b;  // matches g_rel_build
static ULONGLONG g_tot_filt_skip, g_tot_filt_pass, g_tot_filt_false,
    g_tot_root_direct;  // v1.8.1 counters
static inline DWORD FiltHash(DWORD k) {
  return ((k >> 3) * 0x85EBCA6Bu) >> (32 - kFiltBits);
}
static inline void FiltSet(DWORD* f, DWORD k) {
  DWORD h = FiltHash(k);
  f[h >> 5] |= 1u << (h & 31);
}
static inline bool FiltMaybe(DWORD k) {
  DWORD h = FiltHash(k);
  return ((g_filt[h >> 5] >> (h & 31)) & 1) != 0;
}
// Starts building the next relevant set and filter (double-buffered; swapped in
// by RebuildCache).
static void RelStartBuild(void) {
  g_rel_build->cur_gen++;
  g_rel_build->count = 0;
  g_rel_build->valid = true;
  memset(g_filt_build, 0, sizeof(g_filt_a));
}
// Called by the walker for an active node n whose frame is g_stack[sp-1]: n and
// every node below it on the stack (its ancestors) become relevant.
static void RelAddActive(DWORD n, int sp) {
  RelTable* t = g_rel_build;
  if (!t->valid) return;
  RelInsert(t, n, 1);
  FiltSet(g_filt_build, n);  // v1.8.1: filter too
  for (int j = sp - 2; j >= 0; j--) {
    if (!RelInsert(t, g_stack[j].node, 2))
      break;  // already there: so are its ancestors
    FiltSet(g_filt_build, g_stack[j].node);
  }
  if (t->count > kRelSize / 2) {
    t->valid = false;
    g_rel_overflows++;
  }
}
// v1.7.3: "tree" set = every node the last full walk visited (double-buffered
// like above)
static RelTable g_tree_a, g_tree_b;
static RelTable* g_tree = &g_tree_a;
static RelTable* g_tree_build = &g_tree_b;
static bool g_tree_valid;
// Tree set (1.7.3): was node k visited by the last full walk? Used by PendMode
// 0 / 2 only.
static BYTE TreeLookup(DWORD k) {
  RelTable* t = g_tree;
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// Adds a visited node to the tree set being built (gives up, marking it
// invalid, if over half full).
static inline void TreeAdd(DWORD n) {
  RelTable* t = g_tree_build;
  if (!t->valid) return;
  RelInsert(t, n, 1);
  if (t->count > kRelSize / 2) t->valid = false;
}
static void TreeSwap(void) {
  RelTable* t = g_tree;
  g_tree = g_tree_build;
  g_tree_build = t;
  g_tree_valid = g_tree->valid;
}
static void InvalidateCache(void) {
  g_cache_valid = false;
  g_rel_valid = false;
}
static void PendPrune(void);

// v1.12: pending-node "seen in this walk" check (replaces the per-node tree set
// in PendMode 1/2)
static int g_pend_mode = 1;  // 0 old tree set, 1 new, 2 check (old decides)
static int g_pend_mode_frame = 1;  // mode used by the current full walk
constexpr int kPseenFiltBits = 16;
static DWORD g_pseen_filt[1u << (kPseenFiltBits - 5)];
static std::vector<DWORD>
    g_pseen_key;  // open addressing, power of two, 0 = empty
static std::vector<BYTE> g_pseen_seen;
static DWORD g_pseen_mask;
static bool g_pseen_on;  // built for this walk
static DWORD g_pend_pruned_win, g_pend_unsafe_win, g_pend_extra_win,
    g_pend_count_last;
static ULONGLONG g_tot_pend_unsafe, g_tot_pend_extra, g_tot_pend_pruned;
static inline DWORD PseenHash(DWORD k) { return (k >> 3) * 2654435761u; }
static inline DWORD PseenFiltHash(DWORD k) {
  return ((k >> 3) * 0x85EBCA6Bu) >> (32 - kPseenFiltBits);
}
// Builds the per-walk "seen" table for the pending nodes (PendMode 1): a small
// hash table plus an 8 KB bit filter, so each node the walk visits costs one
// bit test (PseenVisit).
static void PseenBuild(const std::vector<DWORD>& list) {
  memset(g_pseen_filt, 0, sizeof(g_pseen_filt));
  DWORD cap = 64;
  while (cap < list.size() * 2 + 2) cap <<= 1;
  g_pseen_key.assign(cap, 0);
  g_pseen_seen.assign(cap, 0);
  g_pseen_mask = cap - 1;
  for (size_t i = 0; i < list.size(); i++) {
    DWORD k = list[i];
    if (!k) continue;
    DWORD h = PseenHash(k) & g_pseen_mask;
    while (g_pseen_key[h] && g_pseen_key[h] != k) h = (h + 1) & g_pseen_mask;
    g_pseen_key[h] = k;
    DWORD f = PseenFiltHash(k);
    g_pseen_filt[f >> 5] |= 1u << (f & 31);
  }
  g_pseen_on = true;
}
static inline void PseenVisit(DWORD n)  // every visited node: one bit test
{
  DWORD f = PseenFiltHash(n);
  if (!((g_pseen_filt[f >> 5] >> (f & 31)) & 1)) return;
  DWORD h = PseenHash(n) & g_pseen_mask;
  for (;;) {
    DWORD k = g_pseen_key[h];
    if (!k) return;
    if (k == n) {
      g_pseen_seen[h] = 1;
      return;
    }
    h = (h + 1) & g_pseen_mask;
  }
}
static bool PseenWasSeen(DWORD n)  // false = not seen or unknown (keep)
{
  if (!g_pseen_on || g_pseen_key.empty()) return false;
  DWORD h = PseenHash(n) & g_pseen_mask;
  for (;;) {
    DWORD k = g_pseen_key[h];
    if (!k) return false;
    if (k == n) return g_pseen_seen[h] != 0;
    h = (h + 1) & g_pseen_mask;
  }
}
// Makes the nodes that did work in this full walk the new cache: per-root
// ranges (g_croots), node list (g_cache), hint slots, and swaps in the relevant
// set / filter built by the same walk. Then prunes the pending set. Called only
// after a clean, fully checked full walk.
static void RebuildCache(void) {
  g_croots.clear();
  for (size_t i = 0; i < g_frame_roots.size(); i++)
    if (g_frame_roots[i].e > g_frame_roots[i].b)
      g_croots.push_back(g_frame_roots[i]);
  g_cache.swap(g_actual);
  g_cache_valid = true;
  if (g_hints.size() < g_cache.size())
    g_hints.resize(g_cache.size() +
                   1024);  // v1.9 (old slots: checked before use)
  RelTable* t = g_rel;
  g_rel = g_rel_build;
  g_rel_build = t;
  DWORD* f = g_filt;
  g_filt = g_filt_build;
  g_filt_build = f;
  g_rel_valid = g_rel->valid;
  PendPrune();
}

// v1.7.1: parent pointer check (R6) for every active node
static DWORD g_cen_parent_mismatches;
static ULONGLONG g_tot_parent_mismatches;
static int g_parent_details;

// v1.7: the walker has just finished node n's own work and popped it (sp =
// frames left). A cached walk resuming here would rebuild the stack from n's
// parent chain (+0x18) up to the current root, each level pointing at the next
// child to visit. Check that this equals the real walker's stack.
static DWORD g_chain[kMaxDepth];
static void StackCheck(DWORD n, int sp, const char* why) {
  g_cen_stack_checks++;
  g_tot_stack_checks++;
  int k = 0;
  DWORD x = n;
  bool ok = true;
  while (x != g_cur_root) {
    DWORD p = GameDword(x + 0x18);
    if (!p || k >= kMaxDepth) {
      ok = false;
      break;
    }
    g_chain[k++] = p;
    x = p;
  }
  bool chain_ok = ok;
  if (ok && k != sp) ok = false;
  for (int j = 0; ok && j < sp; j++) {
    DWORD en = g_chain[k - 1 - j];
    DWORD ec = (j == sp - 1) ? GameDword(n) : g_chain[k - 2 - j];
    if (g_stack[j].node != en || g_stack[j].child != ec) ok = false;
  }
  if (!ok) {
    g_cen_stack_mismatches++;
    g_tot_stack_mismatches++;
    if (g_stack_details < 50) {
      g_stack_details++;
      Log(g_cache_log,
          "STACK-MISMATCH (%s) frame %lu: node %08lX root %08lX real depth %d, "
          "parent chain %s, chain length %d\n",
          why, g_frame_no, n, g_cur_root, sp,
          chain_ok ? "reached the root" : "did NOT reach the root", k);
    }
  }
}

// Prefetches the three lines of a node the walker reads first: links, flags
// (+0x1F4), cut (+0x258).
static inline void Prefetch3(DWORD n) {
  if (!n) return;
  _mm_prefetch((const char*)n, _MM_HINT_T0);
  _mm_prefetch((const char*)(n + 0x1F4), _MM_HINT_T0);
  _mm_prefetch((const char*)(n + 0x258), _MM_HINT_T0);
}

static void WalkLoop(int sp, bool dry);
// Full walk of one root's subtree in the game's exact order (iterative version
// of 0x48FB50). dry = true (COMPARE): only records which nodes would do work,
// calls nothing in the game.
static void Walk(DWORD root, bool dry) {
  g_stack[0].node = root;
  g_stack[0].child = GameDword(root + 0x0C);
  if (dry) {
    g_dry_visits++;
    if (IsActive(root)) g_dry.push_back(root);
  } else {
    g_visits++;
    if (g_census_on) {
      if (g_pend_mode_frame != 1) TreeAdd(root);
      if (g_pseen_on) PseenVisit(root);
    }
  }  // v1.7.3; v1.12
  WalkLoop(1, dry);
}

// v1.7.5: the walker loop, also used to resume after a cached node (stack
// prepared by caller)
static void WalkLoop(int sp, bool dry) {
  while (sp > 0) {
    Frame* f = &g_stack[sp - 1];
    DWORD c = f->child;
    DWORD cnext = c ? GameDword(c) : 0;
    if (cnext != 0) {  // c is a real child (not the sentinel)
      if (sp >=
          kMaxDepth) {  // too deep: hand this subtree to the original code
        if (dry) {
          g_dry_aborted = true;
          return;
        }
        g_fallbacks++;
        g_frame_fallback = true;  // v1.6: subtree not recorded by the census
        CallOriginal(c);  // g_in_walk is set, so nested visits go straight to
                          // the original
        f->child = GameDword(c);
        continue;
      }
      if (g_has_sse)
        Prefetch3(
            cnext);  // v1.4: prefetch is an SSE instruction: only if supported
      g_stack[sp].node = c;
      g_stack[sp].child = GameDword(c + 0x0C);
      sp++;
      if (dry) {
        g_dry_visits++;
        if (IsActive(c)) g_dry.push_back(c);
      } else {
        g_visits++;
        if (g_census_on) {
          if (g_pend_mode_frame != 1) TreeAdd(c);
          if (g_pseen_on) PseenVisit(c);
        }
      }  // v1.7.3; v1.12
    } else {  // all children done: this node's own work
      DWORD n = f->node;
      bool did = false;
      if (!dry && IsActive(n)) {
        g_active++;
        if (g_census_on) {
          g_actual.push_back(n);  // v1.6: active at the moment of its own work
          RelAddActive(n, sp);
          if (g_diag_on) {  // v1.7.5: diagnostics only in CACHE-COMPARE
            DWORD wp = sp >= 2 ? g_stack[sp - 2].node
                               : 0;  // v1.7.1: parent as the walk sees it
            DWORD pp = GameDword(n + 0x18);
            if (pp != wp) {
              g_cen_parent_mismatches++;
              g_tot_parent_mismatches++;
              if (g_parent_details < 50) {
                g_parent_details++;
                Log(g_cache_log,
                    "PARENT-MISMATCH frame %lu: node %08lX +18 %08lX walk "
                    "parent %08lX depth %d root %08lX owner %08lX\n",
                    g_frame_no, n, pp, wp, sp - 1, g_cur_root,
                    GameDword(n + 0x1C));
              }
            }
          }
        }
        unsigned __int64 t0 =
            __rdtsc();  // v1.3.1: time the game's per-node work
        CallSelf(n);
        g_self_ticks += __rdtsc() - t0;
        did = true;
      }
      sp--;
      if (sp > 0) {
        Frame* p = &g_stack[sp - 1];
        p->child = GameDword(
            p->child);  // next sibling, read after the subtree finished
      }
      if (did && g_census_on) {  // v1.7: resume point / sampled check
        if (g_walk_dirty_new && g_resume_idx < 0) {
          g_resume_idx = static_cast<long>(g_actual.size());
          if (g_diag_on) StackCheck(n, sp, "resume");
        } else if (g_diag_on && g_stack_sample_at &&
                   (g_active % g_stack_sample_at) ==
                       0) {  // v1.7.1: every 1000th
          StackCheck(n, sp, "sample");
        }
      }
    }
  }
}

// v1.7.5: resume a full walk right after cached node n's own work, inside root
// `root`. The stack is rebuilt from n's parent chain (+0x18), as validated by
// StackCheck.
static bool WalkResume(DWORD n, DWORD root) {
  int k = 0;
  DWORD x = n;
  while (x != root) {
    DWORD p = GameDword(x + 0x18);
    if (!p || k >= kMaxDepth) return false;
    g_chain[k++] = p;
    x = p;
  }
  for (int j = 0; j < k; j++) {
    g_stack[j].node = g_chain[k - 1 - j];
    g_stack[j].child = (j == k - 1) ? GameDword(n) : g_chain[k - 2 - j];
  }
  WalkLoop(k, false);
  return true;
}

// v1.7.6: the cache lines of a node that the per-node work and the pose code
// use (Ghidra).
static DWORD g_pf_dist =
    6;  // v1.9.7: prefetch distance in nodes (1.7.6-1.9.6: 6)
static inline void PrefetchNode(DWORD n) {
  const char* p = reinterpret_cast<const char*>(n);
  _mm_prefetch(p + 0x000, _MM_HINT_T0);
  _mm_prefetch(p + 0x040, _MM_HINT_T0);
  _mm_prefetch(p + 0x100, _MM_HINT_T0);
  _mm_prefetch(p + 0x140, _MM_HINT_T0);
  _mm_prefetch(p + 0x1C0, _MM_HINT_T0);
  _mm_prefetch(p + 0x200, _MM_HINT_T0);
  _mm_prefetch(p + 0x240, _MM_HINT_T0);
}

// v1.9.1: prefetch the key data a node's pose code will read (addresses from
// its hint slot)
struct KeyHint;
static inline void PrefetchKeys(const KeyHint* h);
