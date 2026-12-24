// X3Perf - src/cached_walk.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). The cached walk: CachedRoot, the top-level visit hook
// (TopLevelVisit / Hook_Visit) and the idle-root skip of the loose and scene
// lists. Not a standalone file: it relies on the declarations of the files
// included before it.

// v1.19.30: per-root timing of the full walk on rebuild frames the patch shadow
// predicted (set by PsBegin, defined in patch_shadow.inc, included later).
static bool g_ps_time_roots;
static void PsTimeRoot(DWORD node, unsigned __int64 ticks);

// Cached-frame visit of one root: idle roots are ruled out by a direct compare
// or the bit filter; the expected root runs its cached nodes' work in order
// with prefetching ahead. Returns false if the root order differs from the
// cache (caller walks this root in full); a change during the walk resumes a
// full walk right after the current node (WalkResume).
static bool CachedRoot(DWORD node) {
  // v1.8.1: the next expected cached root is always in the relevant set (its
  // cached nodes and their ancestors were added by the same walk), so it needs
  // no lookup. Any other root: filter first, real lookup only on a filter hit.
  // Same result as 1.8's RelLookup(node).
  if (g_c_root_idx < g_croots.size() && g_croots[g_c_root_idx].root == node)
    g_tot_root_direct++;
  else {
    if (!FiltMaybe(node)) {
      g_tot_filt_skip++;
      return true;
    }  // certainly not relevant: all idle
    g_tot_filt_pass++;
    if (!RelLookup(node)) {
      g_tot_filt_false++;
      return true;
    }  // filter false positive
  }
  if (g_c_root_idx >= g_croots.size() || g_croots[g_c_root_idx].root != node) {
    g_cf_fallback = true;
    g_cf_root_fallbacks++;
    g_tot_cf_fallbacks++;  // root order changed
    return false;
  }
  const RootRec& r = g_croots[g_c_root_idx++];
  const DWORD* c = &g_cache[0];
  const bool pf = g_has_sse;  // prefetch is an SSE instruction
  const bool pk =
      pf && g_key_ok && g_key_fast && g_key_prefetch && g_hints.size() >= r.e;
  if (pf)  // v1.7.6: warm the first few nodes
    for (DWORD k = r.b; k < r.e && k < r.b + g_pf_dist;
         k++) {  // v1.9.7: distance setting
      PrefetchNode(c[k]);
      if (pk) PrefetchKeys(&g_hints[k]);
    }
  for (DWORD i = r.b; i < r.e; i++) {
    if (pf && i + g_pf_dist < r.e) {   // v1.9.7: distance setting
      PrefetchNode(c[i + g_pf_dist]);  // v1.7.6: all lines the work uses
      if (pk)
        PrefetchKeys(&g_hints[i + g_pf_dist]);  // v1.9.1: and its key data
    }
    DWORD n = c[i];
    g_visits++;
    if (!IsActive(n)) continue;
    g_active++;
    g_hint_cur = (i < g_hints.size()) ? &g_hints[i] : 0;
    CallSelf(n);  // v1.7.6: no per-node timer here
    g_hint_cur = 0;
    if (g_walk_dirty_new) {  // a change during the walk: resume in full
      g_cf_fallback = true;
      g_cf_resumes++;
      g_tot_cf_resumes++;
      if (!WalkResume(n, node)) {
        g_cf_chain_fails++;
        g_cache_broken = true;
        Log(g_cache_log,
            "CACHE OFF frame %lu: parent chain of %08lX did not reach root "
            "%08lX during a resume\n",
            g_frame_no, n, node);
      }
      return true;
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
// v1.2: records a nested visit of the original walk (COMPARE), pre-order, at
// entry
static void __cdecl RecordNested(DWORD node) {
  g_live_visits++;
  if (IsActive(node)) g_live.push_back(node);
}

// v1.2: every top-level call from the driver lands here
static void __cdecl TopLevelVisit(DWORD node) {
  int mode = g_frame_mode;
  g_in_walk = 1;
  if (mode == kModeReplacement || mode == kModeCached) {  // v1.7.5: + CACHED
    g_cur_root = node;
    if (g_frame_cached && !g_cf_fallback && CachedRoot(node)) {
      g_in_walk = 0;
      return;
    }
    size_t b = g_actual.size();
    unsigned __int64 tw = g_ps_time_roots ? __rdtsc() : 0;  // v1.19.30
    Walk(node, false);
    if (tw) PsTimeRoot(node, __rdtsc() - tw);
    if (g_census_on) {  // v1.7.5: per-root record for the cache / the check
      size_t e = g_actual.size();
      bool rel = g_rel_valid && RelLookup(node) != 0;
      if (e > b || rel) {
        RootRec rr = {
            node,        static_cast<DWORD>(b), static_cast<DWORD>(e),
            rel,         g_in_loose != 0,       static_cast<BYTE>(g_root_list),
            g_root_scene};
        g_frame_roots.push_back(rr);
      }
    }
    g_in_walk = 0;
    return;
  }
  if (mode == kModeCompare) {
    g_dry.clear();
    g_live.clear();
    g_dry_visits = g_live_visits = 0;
    g_dry_aborted = false;
    Walk(node, true);
    g_recording = 1;
    RecordNested(node);  // the top-level node itself
  }
  g_visits++;  // the top-level node (nested ones are counted in Hook_Visit)
  CallOriginal(node);  // the game's own walk, unchanged
  g_recording = 0;
  g_in_walk = 0;

  if (mode == kModeCompare) {
    if (g_dry_aborted) {
      g_cmp_skipped++;
      return;
    }
    bool same = g_dry_visits == g_live_visits && g_dry.size() == g_live.size();
    size_t first_diff = static_cast<size_t>(-1);
    if (same) {
      for (size_t i = 0; i < g_dry.size(); i++)
        if (g_dry[i] != g_live[i]) {
          same = false;
          first_diff = i;
          break;
        }
    }
    if (!same) {
      g_cmp_mismatch_frames++;
      if (g_mismatch_details < static_cast<DWORD>(g_max_mismatch_details)) {
        g_mismatch_details++;
        Log(g_cmp_log,
            "frame %lu root %08lX: visits new=%ld orig=%ld, active new=%u "
            "orig=%u, first difference at #%d (new %08lX, orig %08lX)\n",
            g_frame_no, node, g_dry_visits, g_live_visits,
            static_cast<unsigned>(g_dry.size()),
            static_cast<unsigned>(g_live.size()), static_cast<int>(first_diff),
            first_diff != static_cast<size_t>(-1) ? g_dry[first_diff] : 0,
            first_diff != static_cast<size_t>(-1) ? g_live[first_diff] : 0);
      }
    }
    g_active += static_cast<LONG>(g_live.size());
  }
}

// v1.9.8: call the visit at 0x48FB50 exactly as the driver does (ECX = node, no
// stack arguments)
// clang-format off
__declspec(naked) static void __cdecl CallVisitTop(DWORD /*node*/)
{
    __asm {
        push ebx
        push esi
        push edi
        push ebp
        mov  ecx, [esp + 20]
        mov  eax, 0x0048FB50
        call eax
        pop  ebp
        pop  edi
        pop  esi
        pop  ebx
        ret
    }
}
// clang-format on
static const DWORD kAddrLoose = 0x0048FE05;
static const BYTE kSigLoose[15] = {0x74, 0x13, 0x8B, 0xCE, 0xE8,
                                   0x42, 0xFD, 0xFF, 0xFF, 0x8B,
                                   0x36, 0x39, 0x1E, 0x75, 0xF3};
static DWORD g_loose_exit = 0x0048FE14;
static bool g_loose_ok;
static int g_loose_skip =
    1;  // v1.9.9: skip mode 2 = loose + scenes, 1 = loose only, 0 = off
static DWORD g_scene_visits;  // v1.9.9: per window
static ULONGLONG g_tot_scene_visits;
static DWORD g_loose_visits;  // per window: loose-list visits made (both paths)
static ULONGLONG g_tot_loose_visits;
// Replaces the driver's loop over the loose-node list (manager +0x28). Cached
// frames visit only the cached roots marked loose, in order; full frames walk
// the list exactly like the game. If a cached root falls back to full walking,
// the rest of the list is walked from there.
static void __cdecl LooseLoopC(
    DWORD x)  // x: node to start at (the list ends at the node whose next is 0)
{
  g_root_list = 1;
  g_root_scene = 0;
  if (g_loose_skip && g_frame_cached && !g_cf_fallback) {
    while (g_c_root_idx < g_croots.size() && g_croots[g_c_root_idx].loose) {
      DWORD n = g_croots[g_c_root_idx].root;
      g_loose_visits++;
      CallVisitTop(n);      // -> TopLevelVisit -> CachedRoot
      if (g_cf_fallback) {  // full walking from here: resume the list after n
        g_in_loose = 1;
        for (DWORD y = *reinterpret_cast<volatile DWORD*>(n);
             *reinterpret_cast<volatile DWORD*>(y);
             y = *reinterpret_cast<volatile DWORD*>(y)) {
          g_loose_visits++;
          CallVisitTop(y);
        }
        g_in_loose = 0;
        g_root_list = 0;
        return;
      }
    }
    g_root_list = 0;
    return;
  }
  g_in_loose = 1;
  for (; *reinterpret_cast<volatile DWORD*>(x);
       x = *reinterpret_cast<volatile DWORD*>(x)) {
    g_loose_visits++;
    CallVisitTop(x);
  }
  g_in_loose = 0;
  g_root_list = 0;
}

// v1.9.9: the scene lists (0x48FE1A-0x48FE5A): for each scene, roots at +8,
// then at +0x1C
static const DWORD kAddrScenes = 0x0048FE1A;
// clang-format off
static const BYTE  kSigScenes[71] = { 0x8B,0x0D,0x4C,0x46,0x60,0x00,0x8B,0x79,0x18,0x83,0x3F,0x00,0x74,0x39,0x8B,0x77,0x08,
    0x83,0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x19,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x77,0x1C,0x83,
    0x3E,0x00,0x74,0x0E,0x8B,0xCE,0xE8,0x03,0xFD,0xFF,0xFF,0x8B,0x36,0x83,0x3E,0x00,0x75,0xF2,0x8B,0x3F,0x83,0x3F,0x00,
    0x75,0xCD,0x8B,0x1D,0x08,0x47,0x60,0x00 };
// clang-format on
static DWORD g_scenes_exit =
    0x0048FE5B;  // mov ebx,[0x604708], then the 0x1000 list
static bool g_scenes_ok;
static void SceneListFull(DWORD scene, int list,
                          DWORD start)  // visit start .. end of that list
{
  g_root_list = list;
  g_root_scene = scene;
  for (DWORD y = start; *reinterpret_cast<volatile DWORD*>(y);
       y = *reinterpret_cast<volatile DWORD*>(y)) {
    g_scene_visits++;
    CallVisitTop(y);
  }
}
static void ScenesFullFrom(DWORD scene)  // this scene and all after it, in full
{
  for (; *reinterpret_cast<volatile DWORD*>(scene);
       scene = *reinterpret_cast<volatile DWORD*>(scene)) {
    SceneListFull(scene, 2, *reinterpret_cast<volatile DWORD*>(scene + 0x08));
    SceneListFull(scene, 3, *reinterpret_cast<volatile DWORD*>(scene + 0x1C));
  }
}
// Replaces the driver's loop over every scene's root lists (+8, then +0x1C).
// Same scheme as LooseLoopC: cached frames visit only cached scene roots; a
// fallback continues the full walk exactly where the game would be (rest of
// this list, the scene's other list, later scenes).
static void __cdecl SceneLoopC(void) {
  DWORD first = *reinterpret_cast<volatile DWORD*>(
      *reinterpret_cast<volatile DWORD*>(0x0060464C) + 0x18);
  if (g_loose_skip >= 2 && g_frame_cached && !g_cf_fallback) {
    while (g_c_root_idx < g_croots.size()) {
      const RootRec r = g_croots[g_c_root_idx];
      if (r.list != 2 && r.list != 3)
        break;  // not from a scene list: leave it to the end check
      g_root_list = r.list;
      g_root_scene = r.scene;
      g_scene_visits++;
      CallVisitTop(r.root);  // -> TopLevelVisit -> CachedRoot
      if (g_cf_fallback) {   // continue in full exactly where the game would be
        SceneListFull(r.scene, r.list,
                      *reinterpret_cast<volatile DWORD*>(r.root));
        if (r.list == 2)
          SceneListFull(r.scene, 3,
                        *reinterpret_cast<volatile DWORD*>(r.scene + 0x1C));
        ScenesFullFrom(*reinterpret_cast<volatile DWORD*>(r.scene));
        g_root_list = 0;
        return;
      }
    }
    g_root_list = 0;
    return;
  }
  ScenesFullFrom(first);
  g_root_list = 0;
}
// HOOK CONTRACT  0x48FE1A (driver's scene-list loops), entered by a jmp. pushad
// / popad keep
//   every register; SceneLoopC does the visits; continues at 0x48FE5B.
//   Signature: kSigScenes.
// clang-format off
__declspec(naked) static void Hook_Scenes(void)   // at 0x48FE1A
{
    __asm {
        pushad
        call SceneLoopC
        popad
        jmp  dword ptr [g_scenes_exit]
    }
}
// clang-format on
// HOOK CONTRACT  0x48FE07 (driver's loose-list loop), entered by a jmp. In: ESI
// = first node.
//   pushad / popad keep every register; LooseLoopC does the visits; continues
//   at 0x48FE14. Signature: kSigLoose.
// clang-format off
__declspec(naked) static void Hook_Loose(void)   // at 0x48FE07; ESI = node to visit next
{
    __asm {
        pushad
        push esi
        call LooseLoopC
        add  esp, 4
        popad
        jmp  dword ptr [g_loose_exit]   // 0x48FE14: mov ebx,[0x604708] and the scene lists
    }
}
// clang-format on
// HOOK CONTRACT  0x48FB50 (per-node visit, thiscall ECX = node), entered by a
// jmp at its start.
//   Top-level calls from the driver (g_in_walk == 0) go to TopLevelVisit, which
//   may walk the subtree itself; nested calls (inside the game's own recursion)
//   are counted, recorded in COMPARE, and continue in the original code through
//   the trampoline. Flags and registers are preserved where the original code
//   needs them. Signature: kSigVisit.
// clang-format off
__declspec(naked) static void Hook_Visit(void)
{
    __asm {
        cmp  dword ptr [g_in_walk], 0              ; v1.2: top-level call from the driver?
        jne  nested
        push ecx
        call TopLevelVisit
        add  esp, 4
        ret
    nested:                                       ; recursion inside the original walk
        add  dword ptr [g_visits], 1
        cmp  dword ptr [g_recording], 0
        je   go_on
        pushfd
        pushad
        push ecx
        call RecordNested
        add  esp, 4
        popad
        popfd
    go_on:
        jmp  dword ptr [g_tramp_visit]
    }
}
// clang-format on
