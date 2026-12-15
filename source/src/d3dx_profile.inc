// X3Perf - src/d3dx_profile.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). D3DX profile: a measurement-only feature (D3DXProfile=1,
// off by default) that counts calls to the D3DX effect methods and the
// preshader interpreter, times them, and records which game code calls them.
// Writes X3Perf-d3dx.log. Not a standalone file: it relies on the
// declarations of the files included before it.
//
// HOOK CONTRACT (v1.19.9)
// - Effect methods: 23 entries of the CEffect method table in d3dx9_37.dll
//   (shared by every effect object) are pointed at wrappers with the same
//   __stdcall signature. Each wrapper reads the time stamp counter, calls the
//   original, adds the time and records its return address (the caller).
//   Times are inclusive: ApplyParameterBlock, for example, includes preshader
//   runs and the game's own state-manager callbacks. Setters also count
//   repeated values (DxCheckSame).
// - v1.19.12: CEffect::EvaluatePreShader (__thiscall, 2 arguments) is also
//   hot-patched: runs, time, and runs where none of the preshader's inputs
//   changed since the pass last ran (DxEvalPre).
// - v1.19.13: preshader shadow (D3DXPreShadow=1): for those runs, copies the
//   preshader's output constants before the run and compares them after it
//   (DxShadowCollect, DxShadowCompare). The game's results are not changed.
// - FXLExecutePreSortVM (preshader interpreter, __stdcall, 14 arguments) and
//   CEffect::FindValueByName (__thiscall, 3 arguments): their first five bytes
//   (mov edi,edi / push ebp / mov ebp,esp) become a jump to a wrapper, which
//   calls a trampoline holding those bytes.
// - Before patching, the module's size, every method-table entry and both
//   entry byte patterns are checked against the game's d3dx9_37.dll
//   (SHA-256 c2ccb84c...); any difference turns the profile off.
// Names and addresses come from Microsoft's public symbols for this DLL
// (d3dx9_37.pdb, identity A8809703-FE11-45F8-B30A-B71CB3011240, age 1).

constexpr DWORD kDxImageSize = 0x003B7000;
constexpr DWORD kDxRvaVtable = 0x00012278;  // CEffect method table
constexpr DWORD kDxRvaPreVm = 0x0022C6CC;   // D3DXShader::FXLExecutePreSortVM
constexpr DWORD kDxRvaFindByName = 0x00241E61;  // CEffect::FindValueByName
constexpr DWORD kDxRvaEvalPre =
    0x0024B67C;  // CEffect::EvaluatePreShader (v1.19.12)
constexpr DWORD kGameCodeStart = 0x00401000;
constexpr DWORD kGameCodeEnd = 0x0073A000;

struct DxMethod {
  int index;  // entry in the method table
  int args;   // stack arguments including the object pointer
  const char* name;
  DWORD rva;  // expected target (relative to the module base)
};
// clang-format off
static const DxMethod kDxMethods[] = {
    {9, 3, "GetParameterByName", 0x00241FBD},  {13, 2, "GetTechniqueByName", 0x0023F373},
    {20, 4, "SetValue", 0x0024B915},           {22, 3, "SetBool", 0x00248E59},
    {26, 3, "SetInt", 0x00248CB2},             {30, 3, "SetFloat", 0x00249A3D},
    {32, 4, "SetFloatArray", 0x0024967E},      {34, 3, "SetVector", 0x002486CB},
    {36, 4, "SetVectorArray", 0x0024806F},     {38, 3, "SetMatrix", 0x0024853E},
    {40, 4, "SetMatrixArray", 0x00248216},     {44, 3, "SetMatrixTranspose", 0x00248600},
    {52, 3, "SetTexture", 0x00248A10},         {58, 2, "SetTechnique", 0x002440E5},
    {62, 3, "IsParameterUsed", 0x00240603},    {63, 3, "Begin", 0x0024B2C3},
    {64, 2, "BeginPass", 0x0024D48B},          {65, 1, "CommitChanges", 0x0024D316},
    {66, 1, "EndPass", 0x00242FC4},            {67, 1, "End", 0x00242E4B},
    {73, 1, "BeginParameterBlock", 0x0024EE55}, {74, 1, "EndParameterBlock", 0x0024DC1B},
    {75, 2, "ApplyParameterBlock", 0x0024D960},
};
static const BYTE kSigHotPatch[5] = {0x8B, 0xFF, 0x55, 0x8B, 0xEC};
// clang-format on
constexpr int kDxNumMethods = sizeof(kDxMethods) / sizeof(kDxMethods[0]);
constexpr int kDxPreVm = kDxNumMethods;  // statistics slot
constexpr int kDxFindByName = kDxNumMethods + 1;
constexpr int kDxEvalPre = kDxNumMethods + 2;       // v1.19.12
constexpr int kDxEvalPreConst = kDxNumMethods + 3;  // v1.19.12 (count only)
constexpr int kDxPreShadow = kDxNumMethods + 4;     // v1.19.13
constexpr int kDxPreControl = kDxNumMethods + 5;    // v1.19.13
constexpr int kDxNumStats = kDxNumMethods + 6;

struct DxStat {
  unsigned __int64 cycles;
  DWORD calls;
  DWORD same;  // setters: value equal to the last one set for this parameter
};
static DxStat g_dxp_win[kDxNumStats];  // this second
static DWORD g_dxp_orig[kDxNumStats];  // originals / trampolines
static DWORD g_dxp_base;               // run-time address of d3dx9_37.dll
static bool g_dxp_ok;
static int g_d3dx_prof;
static FILE* g_dxp_log;

// Call sites: (statistic, caller) -> calls and time, reset every 60 s.
struct DxSite {
  DWORD key_stat;  // statistic index + 1 (0 = empty)
  DWORD caller;
  DWORD calls;
  unsigned __int64 cycles;
};
constexpr int kDxSiteSlots = 1024;
static DxSite g_dxp_sites[kDxSiteSlots];
static DWORD g_dxp_site_overflow;
static DWORD g_dxp_find_seen;  // FindValueByName calls (sampling counter)

static void DxAccount(int k, unsigned __int64 t0, DWORD caller) {
  unsigned __int64 dt = __rdtsc() - t0;
  g_dxp_win[k].calls++;
  g_dxp_win[k].cycles += dt;
  if (!caller) return;
  DWORD h = ((caller * 2654435761u) ^ static_cast<DWORD>(k * 40503)) &
            (kDxSiteSlots - 1);
  for (int probe = 0; probe < 16; probe++) {
    DxSite& s = g_dxp_sites[(h + probe) & (kDxSiteSlots - 1)];
    if (s.key_stat == static_cast<DWORD>(k + 1) && s.caller == caller) {
      s.calls++;
      s.cycles += dt;
      return;
    }
    if (s.key_stat == 0) {
      s.key_stat = k + 1;
      s.caller = caller;
      s.calls = 1;
      s.cycles = dt;
      return;
    }
  }
  g_dxp_site_overflow++;
}

// Repeated values: for the setters, remembers the last value set for each
// (effect, parameter) and counts calls that set the same bytes again. D3DX
// itself skips unchanged SetInt / SetFloat / SetBool values, but not matrices,
// vectors or arrays, which mark dependants (preshaders) for re-evaluation.
// Only values set through these calls are known, so this is an upper bound for
// what a cache could skip. Checked before the timed call, so it does not add
// to the method times.
struct DxLast {
  DWORD effect;
  DWORD handle;
  DWORD len;
  BYTE bytes[64];
};
constexpr int kDxLastSlots = 4096;
static DxLast g_dxp_last[kDxLastSlots];

static void DxCheckSame(int k, DWORD self, DWORD handle, DWORD c, DWORD d) {
  const BYTE* p;
  DWORD len;
  switch (kDxMethods[k].index) {
    case 22:
    case 26:
    case 30:
    case 52:  // SetBool, SetInt, SetFloat, SetTexture
      p = reinterpret_cast<const BYTE*>(&c);
      len = 4;
      break;
    case 34:  // SetVector
      p = reinterpret_cast<const BYTE*>(c);
      len = 16;
      break;
    case 38:
    case 44:  // SetMatrix, SetMatrixTranspose
      p = reinterpret_cast<const BYTE*>(c);
      len = 64;
      break;
    case 32:  // SetFloatArray (count of floats)
      p = reinterpret_cast<const BYTE*>(c);
      len = d * 4;
      break;
    case 20:  // SetValue (bytes)
      p = reinterpret_cast<const BYTE*>(c);
      len = d;
      break;
    default:
      return;
  }
  if (!p || len == 0 || len > 64) return;
  DWORD h = ((self * 2654435761u) ^ (handle * 40503u)) & (kDxLastSlots - 1);
  DxLast& e = g_dxp_last[h];
  if (e.effect == self && e.handle == handle && e.len == len &&
      memcmp(e.bytes, p, len) == 0) {
    g_dxp_win[k].same++;
    return;
  }
  e.effect = self;
  e.handle = handle;
  e.len = len;
  memcpy(e.bytes, p, len);
}

typedef DWORD(__stdcall* DxFn1)(DWORD);
typedef DWORD(__stdcall* DxFn2)(DWORD, DWORD);
typedef DWORD(__stdcall* DxFn3)(DWORD, DWORD, DWORD);
typedef DWORD(__stdcall* DxFn4)(DWORD, DWORD, DWORD, DWORD);

template <int K>
static DWORD __stdcall DxWrap1(DWORD a) {
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxFn1>(g_dxp_orig[K])(a);
  DxAccount(K, t0, reinterpret_cast<DWORD>(_ReturnAddress()));
  return r;
}
template <int K>
static DWORD __stdcall DxWrap2(DWORD a, DWORD b) {
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxFn2>(g_dxp_orig[K])(a, b);
  DxAccount(K, t0, reinterpret_cast<DWORD>(_ReturnAddress()));
  return r;
}
template <int K>
static DWORD __stdcall DxWrap3(DWORD a, DWORD b, DWORD c) {
  DxCheckSame(K, a, b, c, 0);
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxFn3>(g_dxp_orig[K])(a, b, c);
  DxAccount(K, t0, reinterpret_cast<DWORD>(_ReturnAddress()));
  return r;
}
template <int K>
static DWORD __stdcall DxWrap4(DWORD a, DWORD b, DWORD c, DWORD d) {
  DxCheckSame(K, a, b, c, d);
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxFn4>(g_dxp_orig[K])(a, b, c, d);
  DxAccount(K, t0, reinterpret_cast<DWORD>(_ReturnAddress()));
  return r;
}

// One wrapper per entry of kDxMethods, matching its argument count.
// clang-format off
static void* const kDxWrappers[kDxNumMethods] = {
    reinterpret_cast<void*>(&DxWrap3<0>),  reinterpret_cast<void*>(&DxWrap2<1>),
    reinterpret_cast<void*>(&DxWrap4<2>),  reinterpret_cast<void*>(&DxWrap3<3>),
    reinterpret_cast<void*>(&DxWrap3<4>),  reinterpret_cast<void*>(&DxWrap3<5>),
    reinterpret_cast<void*>(&DxWrap4<6>),  reinterpret_cast<void*>(&DxWrap3<7>),
    reinterpret_cast<void*>(&DxWrap4<8>),  reinterpret_cast<void*>(&DxWrap3<9>),
    reinterpret_cast<void*>(&DxWrap4<10>), reinterpret_cast<void*>(&DxWrap3<11>),
    reinterpret_cast<void*>(&DxWrap3<12>), reinterpret_cast<void*>(&DxWrap2<13>),
    reinterpret_cast<void*>(&DxWrap3<14>), reinterpret_cast<void*>(&DxWrap3<15>),
    reinterpret_cast<void*>(&DxWrap2<16>), reinterpret_cast<void*>(&DxWrap1<17>),
    reinterpret_cast<void*>(&DxWrap1<18>), reinterpret_cast<void*>(&DxWrap1<19>),
    reinterpret_cast<void*>(&DxWrap1<20>), reinterpret_cast<void*>(&DxWrap1<21>),
    reinterpret_cast<void*>(&DxWrap2<22>),
};
static const int kDxWrapperArgs[kDxNumMethods] = {
    3, 2, 4, 3, 3, 3, 4, 3, 4, 3, 4, 3, 3, 2, 3, 3, 2, 1, 1, 1, 1, 1, 2};
// clang-format on

// The first return address inside the game's code, from the frame-pointer
// chain (D3DX's functions keep EBP frames).
static DWORD DxGameCaller(void) {
  void* frames[8];
  USHORT n = RtlCaptureStackBackTrace(1, 8, frames, NULL);
  for (USHORT i = 0; i < n; i++) {
    DWORD a = reinterpret_cast<DWORD>(frames[i]);
    if (a >= kGameCodeStart && a < kGameCodeEnd) return a;
  }
  return 0;
}

typedef DWORD(__stdcall* DxPreVmFn)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD,
                                    DWORD, DWORD, DWORD, DWORD, DWORD, DWORD,
                                    DWORD, DWORD);
static DWORD __stdcall DxPreVm(DWORD a1, DWORD a2, DWORD a3, DWORD a4, DWORD a5,
                               DWORD a6, DWORD a7, DWORD a8, DWORD a9,
                               DWORD a10, DWORD a11, DWORD a12, DWORD a13,
                               DWORD a14) {
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxPreVmFn>(g_dxp_orig[kDxPreVm])(
      a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
  DxAccount(kDxPreVm, t0, 0);
  return r;
}

// __thiscall target called as __fastcall: ECX = object, EDX unused; the target
// removes its three stack arguments, as __fastcall expects.
typedef DWORD(__fastcall* DxFindFn)(DWORD, DWORD, DWORD, DWORD, DWORD);
static DWORD __fastcall DxFindByName(DWORD self, DWORD unused, DWORD name,
                                     DWORD len, DWORD flags) {
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxFindFn>(g_dxp_orig[kDxFindByName])(
      self, unused, name, len, flags);
  // Every 8th call: which game code led here (stack walk costs ~1 us).
  DWORD caller = (++g_dxp_find_seen & 7) == 0 ? DxGameCaller() : 0;
  DxAccount(kDxFindByName, t0, caller);
  return r;
}

// v1.19.12: EvaluatePreShader (__thiscall, 2 arguments: SBlock*, SAssignment*)
// runs a shader's preshader. BeginPass marks the pass's shaders as changed on
// every draw, so it runs every time, but it only unpacks inputs whose change
// stamp is newer than the pass's last run (this+0x38). This counts runs where
// no input changed (statistic "same"): with unchanged inputs the interpreter
// recomputes the values it already produced, so these runs are the upper bound
// of what skipping could save. Runs of preshaders without inputs are counted
// separately (EvalPreNoInputs). Offsets from the decompiled EvaluatePreShader
// (Ghidra, d3dx9_37.pdb): assignment+0x38 constant table (0 = no inputs),
// +0x4A input count (16-bit), +0x30 input array (0x18 bytes each, +4 handle);
// handle+8 points to the parameter's change stamp.
static DWORD g_dxp_eval_faults;  // reads that raised an exception
static int DxPreInputsChanged(DWORD self, DWORD assignment) {
  __try {
    if (*reinterpret_cast<const DWORD*>(assignment + 0x38) == 0) return -1;
    WORD n = *reinterpret_cast<const WORD*>(assignment + 0x4A);
    DWORD inputs = *reinterpret_cast<const DWORD*>(assignment + 0x30);
    DWORD last = *reinterpret_cast<const DWORD*>(self + 0x38);
    int changed = 0;
    for (WORD i = 0; i < n; i++) {
      DWORD handle = *reinterpret_cast<const DWORD*>(inputs + i * 0x18 + 4);
      DWORD stamp = **reinterpret_cast<DWORD* const*>(handle + 8);
      if (last < stamp) changed++;
    }
    return changed;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -2;
  }
}

// v1.19.13: preshader shadow. A skip is only safe if a run with unchanged
// inputs writes exactly the output constants that are already there. Where the
// outputs are, from the decompiled EvaluatePreShader: assignment+0x34 is a
// buffer object whose fourth method (GetBufferPointer) returns the preshader's
// description ("desc"). The outputs live in the block's memory (*block), in
// three kinds, each a list of (first register, register count) pairs that
// starts with its number of pairs:
// - floats, if desc+0x4C is not 0: at *block + desc[0x28], list at
//   desc + desc[0x5C], 16 bytes per register;
// - integers, if desc+0x54 is not 0: at *block + desc[0x30], list at
//   desc + desc[0x64], 16 bytes per register;
// - bools, if desc+0x50 is not 0: at *block + desc[0x2C], list at
//   desc + desc[0x60], 4 bytes per register.
// For a run with no changed input, the regions are copied before the run and
// compared after it (statistic PreShadow: calls = runs checked, same = outputs
// identical). Every 16th run with changed inputs is checked the same way
// (PreControl), to show that the comparison does see changes.
struct DxShadowRegion {
  DWORD addr;
  DWORD bytes;
  DWORD first_reg;
  int kind;  // 0 float, 1 integer, 2 bool
};
constexpr int kDxShadowMaxRegions = 64;
constexpr DWORD kDxShadowMaxBytes = 16384;
static DxShadowRegion g_dxs_reg[kDxShadowMaxRegions];
static int g_dxs_nreg;
static BYTE g_dxs_copy[kDxShadowMaxBytes];
static int g_d3dx_preshadow;  // setting D3DXPreShadow
// Session totals (X3Perf.log every 60 s).
static DWORD g_dxs_checked, g_dxs_identical, g_dxs_diff;
static DWORD g_dxs_ctl_checked, g_dxs_ctl_diff;
static DWORD g_dxs_too_big, g_dxs_faults, g_dxs_bytes_max;
static DWORD g_dxs_ctl_seen;
static ULONGLONG g_dxs_last_log;
constexpr DWORD kDxShadowDetails = 16;  // first differences logged in full

// Finds the output regions of this run and copies them. Returns false (and
// counts why) if they cannot be read or are too large.
static bool DxShadowCollect(DWORD block, DWORD assignment) {
  static const DWORD kCountOff[3] = {0x4C, 0x54, 0x50};
  static const DWORD kDestOff[3] = {0x28, 0x30, 0x2C};
  static const DWORD kListOff[3] = {0x5C, 0x64, 0x60};
  static const DWORD kUnit[3] = {16, 16, 4};
  __try {
    DWORD buf = *reinterpret_cast<const DWORD*>(assignment + 0x34);
    DWORD get_ptr = *reinterpret_cast<const DWORD*>(
        *reinterpret_cast<const DWORD*>(buf) + 0xC);
    // Only call into d3dx9_37.dll itself (its buffer class).
    if (get_ptr < g_dxp_base || get_ptr >= g_dxp_base + kDxImageSize) {
      g_dxs_faults++;
      return false;
    }
    typedef DWORD(__stdcall * DxGetPtrFn)(DWORD);
    DWORD desc = reinterpret_cast<DxGetPtrFn>(get_ptr)(buf);
    DWORD base = *reinterpret_cast<const DWORD*>(block);
    g_dxs_nreg = 0;
    DWORD total = 0;
    for (int kind = 0; kind < 3; kind++) {
      if (*reinterpret_cast<const DWORD*>(desc + kCountOff[kind]) == 0)
        continue;
      DWORD dest =
          base + *reinterpret_cast<const DWORD*>(desc + kDestOff[kind]);
      const DWORD* list = reinterpret_cast<const DWORD*>(
          desc + *reinterpret_cast<const DWORD*>(desc + kListOff[kind]));
      DWORD pairs = list[0];
      for (DWORD i = 0; i < pairs; i++) {
        DWORD first = list[1 + i * 2];
        DWORD count = list[2 + i * 2];
        DWORD bytes = count * kUnit[kind];
        if (g_dxs_nreg == kDxShadowMaxRegions ||
            bytes > kDxShadowMaxBytes - total) {
          g_dxs_too_big++;
          return false;
        }
        DxShadowRegion& r = g_dxs_reg[g_dxs_nreg++];
        r.addr = dest + first * kUnit[kind];
        r.bytes = bytes;
        r.first_reg = first;
        r.kind = kind;
        memcpy(g_dxs_copy + total, reinterpret_cast<const void*>(r.addr),
               bytes);
        total += bytes;
      }
    }
    if (total > g_dxs_bytes_max) g_dxs_bytes_max = total;
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_dxs_faults++;
    return false;
  }
}

// Compares the regions with the copy after the run. Returns true if every byte
// is unchanged. If 'report' is set, the first differing register is logged
// (up to kDxShadowDetails times per session).
static bool DxShadowCompare(DWORD block, DWORD assignment, bool report) {
  static const char* const kKind[3] = {"float", "integer", "bool"};
  __try {
    DWORD off = 0;
    for (int i = 0; i < g_dxs_nreg; i++) {
      const DxShadowRegion& r = g_dxs_reg[i];
      const BYTE* now = reinterpret_cast<const BYTE*>(r.addr);
      if (memcmp(now, g_dxs_copy + off, r.bytes) != 0) {
        if (report && g_dxs_diff < kDxShadowDetails) {
          DWORD b = 0;
          while (b < r.bytes && now[b] == g_dxs_copy[off + b]) b++;
          DWORD unit = r.kind == 2 ? 4 : 16;
          DWORD w = b & ~3u;
          Log(g_log,
              "# D3DX preshader shadow DIFFERENCE %lu (inputs unchanged): "
              "assignment %08lX, block %08lX, %s register %lu, before "
              "%08lX, after %08lX\n",
              g_dxs_diff + 1, assignment, block, kKind[r.kind],
              r.first_reg + b / unit,
              *reinterpret_cast<const DWORD*>(g_dxs_copy + off + w),
              *reinterpret_cast<const DWORD*>(now + w));
        }
        return false;
      }
      off += r.bytes;
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_dxs_faults++;
    return true;  // not counted as a difference; counted as a fault
  }
}

typedef DWORD(__fastcall* DxEvalFn)(DWORD, DWORD, DWORD, DWORD);
static DWORD __fastcall DxEvalPre(DWORD self, DWORD unused, DWORD block,
                                  DWORD assignment) {
  int changed = DxPreInputsChanged(self, assignment);
  // v1.19.13: copy the outputs first if this run is checked.
  bool shadow = false, control = false;
  unsigned __int64 ts = 0;
  if (g_d3dx_preshadow) {
    ts = __rdtsc();
    if (changed == 0)
      shadow = DxShadowCollect(block, assignment);
    else if (changed > 0 && (++g_dxs_ctl_seen & 15) == 0)
      control = DxShadowCollect(block, assignment);
    ts = __rdtsc() - ts;
  }
  unsigned __int64 t0 = __rdtsc();
  DWORD r = reinterpret_cast<DxEvalFn>(g_dxp_orig[kDxEvalPre])(
      self, unused, block, assignment);
  if (changed == 0) g_dxp_win[kDxEvalPre].same++;
  if (changed == -1) g_dxp_win[kDxEvalPreConst].calls++;
  if (changed == -2) g_dxp_eval_faults++;
  DxAccount(kDxEvalPre, t0, 0);
  if (shadow || control) {
    unsigned __int64 t1 = __rdtsc();
    if (shadow) {
      g_dxs_checked++;
      if (DxShadowCompare(block, assignment, true)) {
        g_dxs_identical++;
        g_dxp_win[kDxPreShadow].same++;
      } else {
        g_dxs_diff++;
      }
    } else {
      g_dxs_ctl_checked++;
      if (DxShadowCompare(block, assignment, false))
        g_dxp_win[kDxPreControl].same++;
      else
        g_dxs_ctl_diff++;
    }
    // Statistic time = the shadow's own cost (copy + compare).
    DxStat& st = g_dxp_win[shadow ? kDxPreShadow : kDxPreControl];
    st.calls++;
    st.cycles += ts + (__rdtsc() - t1);
  }
  return r;
}

// v1.19.13: every 60 s on the game thread (from FlushWindow): session totals
// of the preshader shadow.
static void DxShadowTick(ULONGLONG now) {
  if (!g_dxp_ok || !g_d3dx_preshadow || now - g_dxs_last_log < 60000) return;
  g_dxs_last_log = now;
  Log(g_log,
      "# D3DX preshader shadow at %.1f s: unchanged-input runs checked %lu, "
      "identical %lu, DIFFERENT %lu; changed-input runs checked %lu, "
      "different %lu; too big %lu, faults %lu, largest output %lu bytes\n",
      (now - g_start_tick) / 1000.0, g_dxs_checked, g_dxs_identical, g_dxs_diff,
      g_dxs_ctl_checked, g_dxs_ctl_diff, g_dxs_too_big, g_dxs_faults,
      g_dxs_bytes_max);
}

// v1.19.12: which state manager the game gave its effects (logged once).
static void DxLogStateManager(void) {
  __try {
    DWORD g = *reinterpret_cast<const DWORD*>(0x00604C34);
    DWORD obj = g ? *reinterpret_cast<const DWORD*>(g + 0x1C) : 0;
    DWORD vt = obj ? *reinterpret_cast<const DWORD*>(obj) : 0;
    Log(g_log,
        "# D3DX state manager: object %08lX, method table %08lX (00562084 = "
        "the game's filtering manager, 00562014 = pass-through)\n",
        obj, vt);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    Log(g_log, "# D3DX state manager: read failed\n");
  }
}

static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n);
static DWORD MakeTrampoline(DWORD addr, int steal);
static bool WriteJump(DWORD addr, int steal, DWORD target);

// Checks the loaded d3dx9_37.dll and builds the trampolines (before threads are
// suspended). Returns false, with a reason in the log, if anything differs.
static bool DxProfPrepare(void) {
  BYTE* dx = reinterpret_cast<BYTE*>(GetModuleHandleA("d3dx9_37.dll"));
  if (!dx) {
    Log(g_log, "# D3DX profile: d3dx9_37.dll not loaded - off\n");
    return false;
  }
  PIMAGE_NT_HEADERS nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
      dx + (reinterpret_cast<PIMAGE_DOS_HEADER>(dx))->e_lfanew);
  if (nt->OptionalHeader.SizeOfImage != kDxImageSize) {
    Log(g_log, "# D3DX profile: d3dx9_37.dll size %08lX differs - off\n",
        nt->OptionalHeader.SizeOfImage);
    return false;
  }
  g_dxp_base = reinterpret_cast<DWORD>(dx);
  const DWORD* vt = reinterpret_cast<const DWORD*>(g_dxp_base + kDxRvaVtable);
  for (int k = 0; k < kDxNumMethods; k++) {
    if (vt[kDxMethods[k].index] != g_dxp_base + kDxMethods[k].rva ||
        kDxWrapperArgs[k] != kDxMethods[k].args) {
      Log(g_log, "# D3DX profile: method table entry %d (%s) differs - off\n",
          kDxMethods[k].index, kDxMethods[k].name);
      return false;
    }
    g_dxp_orig[k] = vt[kDxMethods[k].index];
  }
  if (!BytesMatch(g_dxp_base + kDxRvaPreVm, kSigHotPatch, 5) ||
      !BytesMatch(g_dxp_base + kDxRvaFindByName, kSigHotPatch, 5) ||
      !BytesMatch(g_dxp_base + kDxRvaEvalPre, kSigHotPatch, 5)) {
    Log(g_log, "# D3DX profile: entry bytes differ - off\n");
    return false;
  }
  g_dxp_orig[kDxPreVm] = MakeTrampoline(g_dxp_base + kDxRvaPreVm, 5);
  g_dxp_orig[kDxFindByName] = MakeTrampoline(g_dxp_base + kDxRvaFindByName, 5);
  g_dxp_orig[kDxEvalPre] = MakeTrampoline(g_dxp_base + kDxRvaEvalPre, 5);
  if (!g_dxp_orig[kDxPreVm] || !g_dxp_orig[kDxFindByName] ||
      !g_dxp_orig[kDxEvalPre]) {
    Log(g_log, "# D3DX profile: no memory for trampolines - off\n");
    return false;
  }
  DxLogStateManager();
  return true;
}

// Writes the method-table entries and the three entry jumps (threads
// suspended).
static bool DxProfPatch(void) {
  DWORD* vt = reinterpret_cast<DWORD*>(g_dxp_base + kDxRvaVtable);
  DWORD old;
  if (!VirtualProtect(vt, 79 * 4, PAGE_EXECUTE_READWRITE, &old)) return false;
  for (int k = 0; k < kDxNumMethods; k++)
    vt[kDxMethods[k].index] = reinterpret_cast<DWORD>(kDxWrappers[k]);
  VirtualProtect(vt, 79 * 4, old, &old);
  return WriteJump(g_dxp_base + kDxRvaPreVm, 5,
                   reinterpret_cast<DWORD>(&DxPreVm)) &&
         WriteJump(g_dxp_base + kDxRvaFindByName, 5,
                   reinterpret_cast<DWORD>(&DxFindByName)) &&
         WriteJump(g_dxp_base + kDxRvaEvalPre, 5,
                   reinterpret_cast<DWORD>(&DxEvalPre));
}

static const char* DxStatName(int k) {
  if (k < kDxNumMethods) return kDxMethods[k].name;
  if (k == kDxPreVm) return "PreshaderVM";
  if (k == kDxFindByName) return "FindValueByName";
  if (k == kDxEvalPre) return "EvaluatePreShader";
  if (k == kDxPreShadow) return "PreShadow";
  if (k == kDxPreControl) return "PreControl";
  return "EvalPreNoInputs";
}

// Column header of X3Perf-d3dx.log.
static void DxProfHeader(void) {
  if (!g_dxp_log) return;
  fprintf(g_dxp_log, "seconds,frames,objects_avg");
  for (int k = 0; k < kDxNumStats; k++)
    fprintf(g_dxp_log, ",%s_calls,%s_ms,%s_same", DxStatName(k), DxStatName(k),
            DxStatName(k));
  fprintf(g_dxp_log, ",total_ms\n");
  fflush(g_dxp_log);
}

static ULONGLONG g_dxp_last_sites;

// Once per second on the game thread (from FlushWindow): one row per second
// (calls and milliseconds per frame for each function), and every 60 s the
// call sites with the most time, then resets.
static void DxProfTick(ULONGLONG now, double objects_avg) {
  if (!g_dxp_ok || !g_dxp_log) return;
  double per_frame_ms =
      (g_frames && g_tsc_per_ms > 0) ? 1.0 / (g_tsc_per_ms * g_frames) : 0.0;
  fprintf(g_dxp_log, "%.1f,%lu,%.0f", (now - g_start_tick) / 1000.0, g_frames,
          objects_avg);
  double total = 0;
  for (int k = 0; k < kDxNumStats; k++) {
    double ms = static_cast<double>(g_dxp_win[k].cycles) * per_frame_ms;
    // Inclusive times overlap (methods contain preshader runs and lookups),
    // so the total counts only the top-level effect methods.
    if (k < kDxNumMethods) total += ms;
    fprintf(g_dxp_log, ",%lu,%.4f,%lu", g_dxp_win[k].calls, ms,
            g_dxp_win[k].same);
    g_dxp_win[k].calls = 0;
    g_dxp_win[k].cycles = 0;
    g_dxp_win[k].same = 0;
  }
  fprintf(g_dxp_log, ",%.4f\n", total);
  if (now - g_dxp_last_sites >= 60000) {
    g_dxp_last_sites = now;
    // Up to 60 sites with the most time, simple selection (runs once a minute).
    fprintf(g_dxp_log,
            "# sites at %.1f s (last 60 s): function,caller,calls,ms_total; "
            "overflow %lu\n",
            (now - g_start_tick) / 1000.0, g_dxp_site_overflow);
    for (int n = 0; n < 60; n++) {
      int best = -1;
      for (int i = 0; i < kDxSiteSlots; i++)
        if (g_dxp_sites[i].key_stat && g_dxp_sites[i].calls &&
            (best < 0 || g_dxp_sites[i].cycles > g_dxp_sites[best].cycles))
          best = i;
      if (best < 0) break;
      DxSite& s = g_dxp_sites[best];
      fprintf(g_dxp_log, "# site,%s,%08lX,%lu,%.3f\n",
              DxStatName(static_cast<int>(s.key_stat) - 1), s.caller, s.calls,
              g_tsc_per_ms > 0 ? static_cast<double>(s.cycles) / g_tsc_per_ms
                               : 0.0);
      s.calls = 0;  // mark as printed
    }
    memset(g_dxp_sites, 0, sizeof(g_dxp_sites));
    g_dxp_site_overflow = 0;
  }
  fflush(g_dxp_log);
}
