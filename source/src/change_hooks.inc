// X3Perf - src/change_hooks.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Change hooks that keep the cache correct (kChgHooks table,
// ChgCheck, animation-start wrappers, pending set, new-node recording,
// root-list sort wrapper), census counters, projection pass. Not a standalone
// file: it relies on the declarations of the files included before it.

// ===========================================================================
// v1.6/v1.7: change hooks. v1.7: each call is checked against a rule (see
// DESIGN.md section 2) and marks the cache dirty only if it can change the
// cached list; then the game's own code runs, unchanged.
// ===========================================================================
constexpr int kNumChg = 18;  // v1.7.3: + ListSort
enum {
  kRuleNever,
  kRuleAlways,
  kRuleNotCached,
  kRuleRelevant,
  kRuleRootop,
  kRuleCreate
};  // v1.7 rules (+ v1.7.5 kRuleRootop, v1.10 kRuleCreate)
enum {
  kNodeInNone,
  kNodeInEsi,
  kNodeInEax,
  kNodeInEcx,
  kNodeInArg1
};  // v1.7 where the node is
static const char* kRuleNames[] = {"count only / special",
                                   "always",
                                   "if not cached",
                                   "if relevant",
                                   "if relevant non-root / pending",
                                   "new node active at walk (v1.10)"};
static volatile ULONG g_chg_calls[kNumChg];  // total calls since load
static volatile BYTE
    g_chg_dirty[kNumChg];  // said "dirty" since the last walk start
static volatile BYTE
    g_chg_called[kNumChg];  // v1.7: called at all since the last walk start
static volatile DWORD g_chg_caller[kNumChg];  // last return address seen
static DWORD g_chg_tramp[kNumChg];
static ULONGLONG
    g_chg_during_walk[kNumChg];  // calls made while the walk was running
static ULONGLONG
    g_chg_dirty_frames[kNumChg];  // census frames this hook made dirty
static ULONGLONG g_chg_relevant[kNumChg], g_chg_irrelevant[kNumChg];
static ULONG g_chg_window_base;  // total calls at the last log line
static ULONGLONG g_rel_window_base, g_irr_window_base;

static void __cdecl ChgCheck(int i, DWORD* r);

// v1.7 stub: save all registers, call ChgCheck(index, saved registers),
// restore, then jump to the game's code. Saved block (pushad): [0]EDI [1]ESI
// [2]EBP [3]ESP [4]EBX [5]EDX [6]ECX [7]EAX, then [8] return address, [9] first
// stack argument.
// clang-format off
#define CHG_STUB(IDX) __declspec(naked) static void ChgStub##IDX(void) { __asm { \
    __asm pushad \
    __asm mov  eax, esp \
    __asm push eax \
    __asm push IDX \
    __asm call ChgCheck \
    __asm add  esp, 8 \
    __asm popad \
    __asm jmp  dword ptr [g_chg_tramp + 4*IDX] } }
// clang-format on
CHG_STUB(2)
CHG_STUB(3)
CHG_STUB(4)
CHG_STUB(5)
CHG_STUB(6)
CHG_STUB(7) CHG_STUB(8) CHG_STUB(9) CHG_STUB(10) CHG_STUB(11) CHG_STUB(12)
    CHG_STUB(13) CHG_STUB(14) CHG_STUB(15) CHG_STUB(16)

    // HOOK CONTRACT  0x47D250 (per-object root-list sort, cdecl, one argument =
    // list header).
    //   Wrapper: SortPre, then the game's sort through the trampoline with the
    //   same argument, then SortPost; returns to the caller. Signature:
    //   kChgHooks[17].sig.
    static void Hook_ListSort(
        void);  // v1.7.3: defined after the relevant-set helpers
static void Hook_StartA(void);  // v1.7.4: wrappers, defined below
static void Hook_StartB(void);
struct ChgHook {
  DWORD addr;
  int steal;
  int rule;
  int loc;
  const char* name;
  void (*stub)(void);
  BYTE sig[16];
};
// steal = whole instructions, no relative branches (except 0x48A890: see
// MakeTramp48A890). Node locations from the disassembly / Ghidra (DESIGN.md
// section 2, R5).
// clang-format off
static const ChgHook kChgHooks[kNumChg] = {
 {0x0048F1E0,5,kRuleNever,     kNodeInEsi, "StartAnimA",     Hook_StartA,  {0x51,0x8B,0x44,0x24,0x08,0x53,0x55,0x8B,0xAE,0xE8,0x01,0x00,0x00,0x57,0x8B,0x38}},
 {0x0048F3E0,9,kRuleNever,     kNodeInEsi, "StartAnimB",     Hook_StartB,  {0x51,0x8B,0x0F,0x89,0x86,0x5C,0x02,0x00,0x00,0x6B,0xC0,0x58,0x89,0x8E,0x58,0x02}},
 {0x0048F460,6,kRuleNever,     kNodeInEsi, "StopAnim",       ChgStub2,  {0x8B,0x86,0xF4,0x01,0x00,0x00,0xA9,0x00,0x02,0x00,0x00,0x75,0x3E,0xA8,0x40,0x74}},
 {0x0048F730,7,kRuleAlways,    kNodeInArg1,"KeyframeEvent",  ChgStub3,  {0x6A,0xFF,0x68,0x20,0x02,0x53,0x00,0x64,0xA1,0x00,0x00,0x00,0x00,0x50,0x64,0x89}},
 {0x004875B0,5,kRuleCreate,    kNodeInNone,"NodeCreateA",    ChgStub4,  {0x51,0x53,0x55,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0x84,0xA2,0x08,0x00}},
 {0x00488E40,8,kRuleCreate,    kNodeInNone,"NodeCreateB",    ChgStub5,  {0x51,0x56,0x57,0xBE,0x70,0x02,0x00,0x00,0x56,0xE8,0xF6,0x89,0x08,0x00,0x8B,0xF8}},
 {0x00489510,8,kRuleCreate,    kNodeInNone,"NodeCreateExt",  ChgStub6,  {0x53,0x56,0x57,0xBE,0x90,0x07,0x00,0x00,0x56,0xE8,0x26,0x83,0x08,0x00,0x8B,0xF8}},
 {0x0047A690,6,kRuleAlways,    kNodeInNone,"NodeClone",      ChgStub7,  {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0xA4,0x02,0x00,0x00,0x53,0x56,0x8B,0x75}},
 {0x0048A640,6,kRuleRootop,    kNodeInEax, "AttachToObjA",   ChgStub8,  {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x57,0x8B,0xF8,0x8B,0x47,0x1C,0x85,0xC0,0x74}},
 {0x0048A7C0,6,kRuleRelevant,  kNodeInEax, "AttachToParent", ChgStub9,  {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x08,0x50,0x8B,0xCE,0xE8,0x5E,0xFF}},
 {0x0048A840,6,kRuleRootop,    kNodeInEax, "AttachToObjB",   ChgStub10, {0x56,0x8B,0xF0,0x8B,0x46,0x1C,0x85,0xC0,0x74,0x05,0xE8,0x41,0x00,0x00,0x00,0x8B}},
 {0x0048A730,6,kRuleRootop,    kNodeInEcx, "DetachFromObj",  ChgStub11, {0x51,0x53,0x8B,0x5C,0x24,0x0C,0x56,0x8B,0xF1,0x39,0x5E,0x1C,0x57,0x75,0x72,0x83}},
 {0x0048A890,6,kRuleRootop,    kNodeInEsi, "DetachToLoose",  ChgStub12, {0xF6,0x40,0x18,0x01,0x74,0x35,0x8B,0x86,0x78,0x02,0x00,0x00,0x85,0xC0,0x74,0x24}},
 {0x00488480,6,kRuleRelevant,  kNodeInArg1,"NodeDestroy",    ChgStub13, {0x55,0x8B,0xEC,0x83,0xE4,0xF8,0x51,0x53,0x8B,0x5D,0x08,0x8B,0x83,0xA8,0x01,0x00}},
 {0x00489680,6,kRuleRelevant,  kNodeInEax, "NodeDestroyExt", ChgStub14, {0x53,0x56,0x8B,0xF0,0x33,0xDB,0xF6,0x86,0xF4,0x01,0x00,0x00,0x40,0x57,0x74,0x39}},
 {0x0048A390,6,kRuleAlways,    kNodeInNone,"ObjectDestroy",  ChgStub15, {0x51,0x55,0x8B,0x6C,0x24,0x0C,0x8B,0x45,0x08,0x83,0x38,0x00,0x56,0x57,0x74,0x11}},
 {0x00416310,6,kRuleNever,     kNodeInNone,"SetLinkDirect",  ChgStub16, {0x55,0x8B,0xEC,0x83,0xE4,0xF0,0x81,0xEC,0x94,0x00,0x00,0x00,0x53,0x8B,0x5D,0x08}},
 // v1.7.3: wrapper hook (Hook_ListSort below); rule handled there
 {0x0047D250,5,kRuleNever,     kNodeInNone,"ListSort",       Hook_ListSort, {0x53,0x8B,0x5C,0x24,0x08,0x56,0x8B,0x33,0x33,0xC0,0x39,0x06,0x89,0x44,0x24,0x0C}},
};
// clang-format on
static bool g_chg_ok;  // all 17 hooked (all-or-nothing)

// v1.7.1: relevant set (RelTable, RelLookup, RebuildCache, InvalidateCache) is
// defined before the walker, which now builds it.

// v1.7.3: animation starts on nodes that are not cached: in the tree (visited
// by the last walk) or not, and a few samples followed up after the next walk.
static ULONGLONG g_start_in_tree, g_start_off_tree;
struct StartSampleRec {
  DWORD node, hook, caller, frame, in_tree;
};
static StartSampleRec g_ss[8];
static int g_ss_n, g_ss_logged;
// Records a few animation starts on non-cached nodes (and whether they were in
// the tree) for the follow-up check after the next walk (diagnostics, 1.7.3).
static void StartSample(DWORD node, int hook, DWORD caller) {
  bool in_tree = g_pend_mode_frame != 1 && g_tree_valid &&
                 TreeLookup(node);  // v1.12: not known in PendMode 1
  if (g_pend_mode_frame != 1) {
    if (in_tree)
      g_start_in_tree++;
    else
      g_start_off_tree++;
  }
  if (g_ss_logged < 60 && g_ss_n < 8) {
    StartSampleRec& s = g_ss[g_ss_n++];
    s.node = node;
    s.hook = hook;
    s.caller = caller;
    s.frame = g_frame_no;
    s.in_tree = in_tree;
  }
}

// v1.7.4: nodes that started an animation while not in the scene tree, with
// their parent chains. Attach / detach / destroy of one of them marks the cache
// dirty.
static RelTable g_pend;
static bool g_pend_all;  // overflow: treat every attach / detach as dirty
static DWORD g_pend_count;
static std::vector<DWORD>
    g_pend_list;  // v1.7.5: started nodes behind the set (for pruning)
static ULONGLONG g_start_stopped, g_start_cached, g_start_new;
static void PendChain(DWORD n);
static void PendAdd(DWORD n) {
  if (g_pend_all) return;
  if (g_pend_list.size() >= 65536) {
    g_pend_all = true;
    return;
  }
  g_pend_list.push_back(n);
  PendChain(n);
}
static void PendChain(DWORD n) {
  if (!g_pend.cur_gen) g_pend.cur_gen = 1;
  for (int d = 0; n && d < kMaxDepth; d++) {
    if (!RelInsert(&g_pend, n, 1)) break;
    n = GameDword(n + 0x18);
  }
  if (g_pend.count > kRelSize / 2) g_pend_all = true;
}
// Is node k in the pending set (animation started while not in the scene tree)?
// Overflow of the set makes every node count as pending (safe direction: more
// cache rebuilds).
static BYTE PendLookup(DWORD k) {
  if (g_pend_all) return 1;
  if (!g_pend.cur_gen) return 0;
  DWORD h = RelHash(k);
  for (;;) {
    if (g_pend.gen[h] != g_pend.cur_gen) return 0;
    if (g_pend.key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// v1.7.5: at every rebuild, drop pending nodes that are now in the scene tree
// (just walked) and rebuild the set (parent chains may have changed).
static BYTE TreeBuildLookup(DWORD k) {
  RelTable* t = g_tree_build;
  if (!t->valid) return 1;  // unknown: keep everything
  DWORD h = RelHash(k);
  for (;;) {
    if (t->gen[h] != t->cur_gen) return 0;
    if (t->key[h] == k) return 1;
    h = (h + 1) & (kRelSize - 1);
  }
}
// At each cache rebuild: drops pending nodes the walk has now seen in the tree,
// keeps the rest (when unsure a node is kept), and rebuilds the set with fresh
// parent chains. In PendMode 2 the old and new methods are both evaluated and
// disagreements counted (pend_unsafe).
static void PendPrune(void) {
  if (g_pend_all) return;
  size_t w = 0;
  for (size_t i = 0; i < g_pend_list.size(); i++) {
    DWORD n = g_pend_list[i];
    bool keep;
    if (g_pend_mode_frame == 1)
      keep = !PseenWasSeen(n);
    else {
      keep = !TreeBuildLookup(n);  // 1.7.5 rule (modes 0, 2)
      if (g_pend_mode_frame == 2) {
        bool new_keep = !PseenWasSeen(n);
        if (keep && !new_keep) {
          g_pend_unsafe_win++;
          g_tot_pend_unsafe++;
        }
        if (!keep && new_keep) {
          g_pend_extra_win++;
          g_tot_pend_extra++;
        }
      }
    }
    if (keep)
      g_pend_list[w++] = n;
    else {
      g_pend_pruned_win++;
      g_tot_pend_pruned++;
    }
  }
  g_pend_list.resize(w);
  g_pend.cur_gen++;
  g_pend.count = 0;
  for (size_t i = 0; i < w; i++) PendChain(g_pend_list[i]);
}
static void PendForget(DWORD n)  // node destroyed
{
  for (size_t i = 0; i < g_pend_list.size(); i++)
    if (g_pend_list[i] == n) {
      g_pend_list[i] = g_pend_list.back();
      g_pend_list.pop_back();
      break;
    }
}
static void StartSample(DWORD node, int hook, DWORD caller);
// After the game's StartAnimA / StartAnimB returned.
static void __cdecl StartPost(DWORD node, int i, DWORD caller) {
  g_chg_calls[i]++;
  g_chg_called[i] = 1;
  g_chg_caller[i] = caller;
  bool dirty;
  if (!g_rel_valid || !node)
    dirty = true;
  else if (RelLookup(node) & 1) {
    dirty = false;
    g_start_cached++;
  }  // already cached
  else if (!IsActive(node)) {
    dirty = false;
    g_start_stopped++;
  }  // stopped again at once: no work
  else {
    dirty = true;
    g_start_new++;
    PendAdd(node);  // v1.7.5: every new active start (pruned at rebuild if in
                    // the tree)
    StartSample(node, i, caller);
  }
  if (dirty) {
    g_chg_relevant[i]++;
    g_chg_dirty[i] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
    if (g_ps) PsRecord(node, true);  // v1.19.25: patch shadow
  } else
    g_chg_irrelevant[i]++;
}
// 0x48F1E0: ESI = node, ECX / EDX inputs, 3 stack arguments, callee pops (ret
// 0Ch), returns AL.
// clang-format off
__declspec(naked) static void Hook_StartA(void)
{
    __asm {
        push esi                            ; keep the node
        push dword ptr [esp + 16]           ; argument 3
        push dword ptr [esp + 16]           ; argument 2
        push dword ptr [esp + 16]           ; argument 1
        call dword ptr [g_chg_tramp + 0]     ; the game's StartAnimA (pops its 3 arguments)
        push eax                            ; keep the result
        push dword ptr [esp + 8]            ; caller (our return address)
        push 0
        push dword ptr [esp + 12]           ; node
        call StartPost
        add  esp, 12
        pop  eax
        add  esp, 4
        ret  12
    }
}
// clang-format on
// 0x48F3E0: ESI = node, EAX / EDI inputs, no stack arguments, returns AL.
// clang-format off
__declspec(naked) static void Hook_StartB(void)
{
    __asm {
        push esi
        call dword ptr [g_chg_tramp + 4]     ; the game's StartAnimB
        push eax
        push dword ptr [esp + 8]            ; caller
        push 1
        push dword ptr [esp + 12]           ; node
        call StartPost
        add  esp, 12
        pop  eax
        add  esp, 4
        ret
    }
}
// clang-format on

// v1.10: nodes created since the last walk (recorded at the creation functions'
// success return)
constexpr int kNewMax = 4096;
static DWORD g_new_nodes[kNewMax];
static volatile LONG g_new_n;
static volatile LONG g_new_overflow;
static int g_partial_create = 1;  // 0 off, 1 shadow, 2 on
static DWORD g_new_win, g_new_active_win, g_create_only_win, g_shadow_ok_win,
    g_shadow_bad_win, g_shadow_fb_win;  // per window
static ULONGLONG g_tot_new, g_tot_new_active, g_tot_create_only,
    g_tot_shadow_ok, g_tot_shadow_bad, g_tot_shadow_fb;
static int g_shadow_details;
constexpr unsigned kShadowBit = 0x40000000u;
// Remembers a node created since the last walk (called at the creation
// functions' success returns). The next walk decides whether it matters
// (AnyNewActive).
static void __cdecl NewNodeRecord(DWORD n) {
  LONG k = InterlockedIncrement(&g_new_n) - 1;
  if (k < kNewMax)
    g_new_nodes[k] = n;
  else
    g_new_overflow = 1;
}
static void NewNodeForget(DWORD n)  // destroyed before the walk looked at it
{
  LONG c = g_new_n < kNewMax ? g_new_n : kNewMax;
  for (LONG k = 0; k < c; k++)
    if (g_new_nodes[k] == n) g_new_nodes[k] = 0;
}
static bool AnyNewActive(
    LONG c)  // SEH: unreadable counts as active (full frame)
{
  __try {
    for (LONG k = 0; k < c; k++) {
      DWORD n = g_new_nodes[k];
      if (n && IsActive(n)) return true;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return true;
  }
  return false;
}
static DWORD g_new_back_a = 0x004876E3, g_new_back_b = 0x00488F1A,
             g_new_back_x = 0x00489661;
static const DWORD kNewSites[3] = {0x004876DE, 0x00488F15, 0x0048965C};
static const BYTE kNewSigs[3][5] = {{0x8B, 0xC3, 0x5F, 0x5E, 0x5D},
                                    {0x8B, 0xC7, 0x5F, 0x5E, 0x59},
                                    {0x8B, 0xC7, 0x5F, 0x5E, 0x5B}};
static bool g_new_ok;
// HOOK CONTRACT  NodeCreateA success return 0x4876DE, entered by a jmp. In: EBX
// = new node.
//   Records the node (registers kept by pushad / popad), then re-executes the
//   displaced "mov eax,ebx / pop edi / pop esi / pop ebp" and continues at
//   0x4876E3. Signature: kNewSigs[0].
// clang-format off
__declspec(naked) static void Hook_NewA(void)   // NodeCreateA: node in EBX
{
    __asm {
        pushad
        push ebx
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, ebx
        pop  edi
        pop  esi
        pop  ebp
        jmp  dword ptr [g_new_back_a]
    }
}
// clang-format on
// HOOK CONTRACT  NodeCreateB success return 0x488F15. In: EDI = new node.
// Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ecx", continues at 0x488F1A.
//   Signature: kNewSigs[1].
// clang-format off
__declspec(naked) static void Hook_NewB(void)   // NodeCreateB: node in EDI
{
    __asm {
        pushad
        push edi
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, edi
        pop  edi
        pop  esi
        pop  ecx
        jmp  dword ptr [g_new_back_b]
    }
}
// clang-format on
// HOOK CONTRACT  NodeCreateExt success return 0x48965C. In: EDI = new node.
// Re-executes
//   "mov eax,edi / pop edi / pop esi / pop ebx", continues at 0x489661.
//   Signature: kNewSigs[2].
// clang-format off
__declspec(naked) static void Hook_NewX(void)   // NodeCreateExt: node in EDI
{
    __asm {
        pushad
        push edi
        call NewNodeRecord
        add  esp, 4
        popad
        mov  eax, edi
        pop  edi
        pop  esi
        pop  ebx
        jmp  dword ptr [g_new_back_x]
    }
}
// clang-format on
static void* const kNewStubs[3] = {reinterpret_cast<void*>(&Hook_NewA),
                                   reinterpret_cast<void*>(&Hook_NewB),
                                   reinterpret_cast<void*>(&Hook_NewX)};

// Common handler of the change hooks: finds the node the game function works on
// (from the saved registers / first argument, per kChgHooks table), applies
// that hook's rule and marks the cache dirty only if the change can affect the
// cached list. The game's code then runs unchanged.
static void __cdecl ChgCheck(int i, DWORD* r) {
  g_chg_calls[i]++;
  g_chg_called[i] = 1;
  g_chg_caller[i] = r[8];
  const ChgHook& h = kChgHooks[i];
  DWORD node = 0;
  switch (h.loc) {
    case kNodeInEsi:
      node = r[1];
      break;
    case kNodeInEax:
      node = r[7];
      break;
    case kNodeInEcx:
      node = r[6];
      break;
    case kNodeInArg1:
      node = r[9];
      break;
  }
  if ((i == 13 || i == 14) && node) {
    PendForget(node);
    NewNodeForget(node);
  }  // v1.7.5 / v1.10: destroyed
  bool dirty;
  if (h.rule == kRuleNever)
    dirty = false;
  else if (h.rule == kRuleCreate)
    dirty =
        g_partial_create == 0 || !g_new_ok;  // v1.10: decided at the next walk
  else if (h.rule == kRuleAlways)
    dirty = true;
  else if (!g_rel_valid || !node)
    dirty = true;  // no cache to protect / unknown node
  else {
    BYTE f = RelLookup(node);
    bool hit;
    if (h.rule == kRuleNotCached)
      hit = !(f & 1);
    else if (h.rule == kRuleRootop) {
      // A root node (parent 0) moving between root lists cannot change any
      // subtree: the cached walk checks the root order itself. DetachFromObj
      // (11) only moves ROOT nodes (to the loose list); for a child node it
      // just clears the owner field.
      hit = PendLookup(node) ||
            (i != 11 && f != 0 && GameDword(node + 0x18) != 0);
    } else
      hit = f != 0 || PendLookup(node);  // v1.7.4: + pending
    if (hit)
      g_chg_relevant[i]++;
    else
      g_chg_irrelevant[i]++;
    dirty = hit;
  }
  if (dirty) {
    g_chg_dirty[i] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
  }
  if (g_ps) {  // v1.19.25: patch shadow records
    if (dirty) PsRecord(node, i != 13 && i != 14);
    if ((i == 13 || i == 14) && node) PsRecordDead(node);
  }
}

// v1.7.3: wrapper for the game's root-list sort 0x47D250 (cdecl, one argument:
// the list). Before: record the relevant nodes of the list in order; after:
// compare.
constexpr int kSortMax = 4096;
static DWORD g_sort_before[kSortMax];
static int g_sort_n;
static bool g_sort_too_long;
static ULONGLONG g_sort_changed, g_sort_same;
// Before the game's root-list sort (0x47D250): records the order of the
// relevant nodes in the list.
static void __cdecl SortPre(DWORD list) {
  g_chg_calls[17]++;
  g_chg_called[17] = 1;
  g_sort_n = 0;
  g_sort_too_long = false;
  if (!g_rel_valid || !list) return;
  for (DWORD x = GameDword(list); x && GameDword(x); x = GameDword(x)) {
    if (RelLookup(x)) {
      if (g_sort_n < kSortMax)
        g_sort_before[g_sort_n++] = x;
      else {
        g_sort_too_long = true;
        break;
      }
    }
  }
}
// After the sort: marks the cache dirty only if the relevant nodes' order
// actually changed.
static void __cdecl SortPost(DWORD list) {
  if (!g_rel_valid || !list) return;
  bool changed = g_sort_too_long;
  int k = 0;
  for (DWORD x = GameDword(list); !changed && x && GameDword(x);
       x = GameDword(x)) {
    if (RelLookup(x)) {
      if (k >= g_sort_n || g_sort_before[k] != x) changed = true;
      k++;
    }
  }
  if (k != g_sort_n) changed = true;
  if (changed) {
    g_sort_changed++;
    g_chg_relevant[17]++;
    g_chg_dirty[17] = 1;
    if (g_in_walk) g_walk_dirty_new = 1;
    if (g_ps) {  // v1.19.25: patch shadow: the list's relevant nodes moved
      int m = 0;
      for (DWORD x = GameDword(list); x && GameDword(x); x = GameDword(x))
        if (RelLookup(x) && m++ < kSortMax) PsRecord(x, true);
      if (g_sort_too_long || m == 0) g_ps_unloc = 1;
      PsRecordSorted(list);  // v1.19.29: re-read this list in full
    }
  } else {
    g_sort_same++;
    g_chg_irrelevant[17]++;
  }
}
// clang-format off
__declspec(naked) static void Hook_ListSort(void)
{
    __asm {
        mov  eax, dword ptr [esp + 4]      ; list
        push eax
        call SortPre
        add  esp, 4
        push dword ptr [esp + 4]           ; call the game's sort with the same argument
        call dword ptr [g_chg_tramp + 4*17]
        add  esp, 4
        push dword ptr [esp + 4]
        call SortPost
        add  esp, 4
        ret
    }
}
// clang-format on

static DWORD TakeMask(volatile BYTE* a)  // bit i = flag i set; clears the flags
{
  DWORD m = 0;
  for (int i = 0; i < kNumChg; i++)
    if (a[i]) {
      m |= 1u << i;
      a[i] = 0;
    }
  return m;
}
// Turns a bit mask of change hooks into a readable "NodeDestroy+StartAnimA"
// string for the logs.
static void HookNames(DWORD m, char* buf, size_t n) {
  buf[0] = 0;
  for (int i = 0; i < kNumChg; i++)
    if (m & (1u << i)) {
      if (buf[0]) strncat_s(buf, n, "+", _TRUNCATE);
      strncat_s(buf, n, kChgHooks[i].name, _TRUNCATE);
    }
  if (!buf[0]) strncpy_s(buf, n, "none", _TRUNCATE);
}

// --- census counters (per log window) ---
static int g_project_every = 10, g_max_cache_details = 200, g_cache_details,
           g_stack_every = 50;
static DWORD g_cen_frames, g_cen_hits, g_cen_rebuilds, g_cen_resumes,
    g_cen_uncovered, g_cen_skipped;
static ULONGLONG g_cen_cache_sum, g_cen_actual_sum;
static DWORD g_proj_frames;
static unsigned __int64 g_proj_ticks;
static volatile DWORD g_proj_sink;
static ULONGLONG g_tot_frames, g_tot_hits, g_tot_resumes, g_tot_uncovered,
    g_tot_rebuilds;
static ULONGLONG g_last_hook_dump;

// Read-only pass over the cached list, timed (projected cost of a cached walk's
// traversal).
static void ProjectPass(void) {
  size_t n = g_cache.size();
  if (!n) return;
  const DWORD* c = &g_cache[0];
  DWORD sink = 0;
  unsigned __int64 t0 = __rdtsc();
  for (size_t i = 0; i < n; i++) {
    if (g_has_sse && i + 8 < n) {  // prefetch is an SSE instruction
      DWORD p = c[i + 8];
      _mm_prefetch((const char*)(p + 0x1F4), _MM_HINT_T0);
      _mm_prefetch((const char*)(p + 0x258), _MM_HINT_T0);
    }
    DWORD nd = c[i];
    sink += GameDword(nd + 0x258) ^ GameDword(nd + 0x1F4);
  }
  g_proj_ticks += __rdtsc() - t0;
  g_proj_frames++;
  g_proj_sink += sink;
}

// The first `limit` nodes that did work must appear in the cache in the same
// order. Pointer comparison only.
static size_t CoveredUpTo(size_t limit) {
  size_t j = 0, n = g_cache.size(), i;
  for (i = 0; i < limit; i++) {
    DWORD a = g_actual[i];
    while (j < n && g_cache[j] != a) j++;
    if (j == n) break;
    j++;
  }
  return i;
}
