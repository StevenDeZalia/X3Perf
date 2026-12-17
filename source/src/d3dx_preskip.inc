// X3Perf - src/d3dx_preskip.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Preshader skip (v1.19.14, D3DXPreSkip): D3DX re-runs every
// preshader on every draw; a run whose inputs have not changed since the pass
// last ran recomputes the values already in place, so it is skipped. Also the
// preshader shadow (v1.19.13, D3DXPreShadow) and the EvaluatePreShader
// statistics of the D3DX profile. Not a standalone file: it relies on the
// declarations of the files included before it (d3dx_profile.inc).
//
// HOOK CONTRACT (v1.19.14)
// - CEffect::EvaluatePreShader (__thiscall, ECX = effect, 2 stack arguments:
//   SBlock*, SAssignment*; returns 0) in d3dx9_37.dll: its first five bytes
//   (mov edi,edi / push ebp / mov ebp,esp) become a jump to DxEvalPre, which
//   calls a trampoline holding those bytes. Installed when the profile, the
//   skip or the shadow is on. The module size and entry bytes are checked
//   first.
// - Skip: if no input of the preshader is newer than the pass's last run
//   (DxPreInputsChanged returns 0), DxEvalPre returns 0 without calling D3DX.
//   1.19.13 compared the outputs of 1,993,100 such runs before and after the
//   run: all identical. Runs that cannot be read are never skipped.
// - Check: every 64th skippable run (every one with D3DXPreSkip=2) still runs,
//   with its outputs compared before and after; any difference turns the skip
//   off for the session and is logged.
// - A/B: D3DXPreSkipAB=N switches the skip on <-> off every N seconds (0 = no
//   switching), for a same-session comparison. X3Perf-preskip.log has one row
//   per second.
// - v1.19.18 (measurement, D3DXSetMeasure=1, only with the D3DX profile off):
//   method-table entries 34 (SetVector) and 38 (SetMatrix) point at wrappers
//   (DxSetVector, DxSetMatrix) that call D3DX unchanged and note whether the
//   parameter's stored value changed. SetMatrix / SetVector always restamp the
//   parameter, so a repeated value makes every preshader that reads it look
//   changed. Counted per preshader run with changed inputs: whether every
//   changed input was only set again to the same value since the pass last ran
//   (statistic "step 3": such runs could be skipped if repeated sets were
//   dropped), and the time of those runs. The game's results are not changed.

// Settings and state of the skip.
static int g_d3dx_preshadow;   // D3DXPreShadow (v1.19.13)
static int g_d3dx_preskip;     // D3DXPreSkip: 0 off, 1 on, 2 on + check all
static int g_d3dx_preskip_ab;  // D3DXPreSkipAB: seconds per A/B phase, 0 = none
static bool g_dxk_ok;          // hook installed
static bool g_dxk_active;      // skip on now (A/B phase)
static bool g_dxk_off;         // turned off for the session by a difference
static DWORD g_dxk_orig;       // trampoline
static DWORD g_dxk_base;       // d3dx9_37.dll
static FILE* g_dxk_log;        // X3Perf-preskip.log
static ULONGLONG g_dxk_phase_start;
static DWORD g_dxk_seen;  // skippable runs (check sampling)
constexpr DWORD kDxkCheckEvery = 64;
// This second.
static DWORD g_dxk_evals_win, g_dxk_unchanged_win, g_dxk_skipped_win;
static DWORD g_dxk_checks_win, g_dxk_diff_win;
static unsigned __int64 g_dxk_cycles_win;  // time in DxEvalPre, D3DX included
// Session.
static DWORD g_dxk_skipped, g_dxk_checks, g_dxk_diffs;
static ULONGLONG g_dxk_last_log;

// v1.19.18: repeated SetMatrix / SetVector values (measurement).
// From the decompiled SetMatrix / SetVector: a handle h with
// ((effect+4 | h) & 0x80000003) == 0x80000003 is ~SHandle*; SHandle+0 points
// to the stored value, +8 to the parameter's change stamp. The wrappers copy
// the stored value (64 bytes for a matrix, 16 for a vector: the largest
// sizes), call D3DX, and compare. Per stamp address the table keeps the stamp
// after our last call (seen) and after our last call that changed the value,
// or before a write we did not see (real). An input changed since the pass's
// last run (stamp > this+0x38) is a real change unless its stamp is still the
// one our same-value call left and its last real change is not newer than
// this+0x38. Writes by other setters change the stamp, so they count as real.
constexpr int kDxIdxSetVector = 34, kDxIdxSetMatrix = 38;
constexpr DWORD kDxRvaSetVector = 0x002486CB, kDxRvaSetMatrix = 0x0024853E;
constexpr int kDxsSlots = 8192, kDxsProbes = 32;
struct DxsEntry {
  DWORD stamp_ptr;  // 0 = empty
  DWORD seen;
  DWORD real;
};
static DxsEntry g_dxs3[kDxsSlots];
static int g_d3dx_setm;  // D3DXSetMeasure
static bool g_dxs3_ok;
static DWORD g_dxs3_orig_vec, g_dxs3_orig_mat;
// This second.
static DWORD g_dxs3_sets_win, g_dxs3_same_win, g_dxs3_untracked_win;
static DWORD g_dxs3_runs_win;  // runs skippable only with step 3
static unsigned __int64 g_dxs3_cycles_win;
// Session.
static DWORD g_dxs3_sets, g_dxs3_same, g_dxs3_untracked, g_dxs3_full,
    g_dxs3_runs, g_dxs3_changed_runs, g_dxs3_faults;

static DxsEntry* DxsFind(DWORD stamp_ptr, bool add) {
  DWORD h = (stamp_ptr * 2654435761u) >> 19;  // 13 bits
  for (int probe = 0; probe < kDxsProbes; probe++) {
    DxsEntry& e = g_dxs3[(h + probe) & (kDxsSlots - 1)];
    if (e.stamp_ptr == stamp_ptr) return &e;
    if (e.stamp_ptr == 0) {
      if (!add) return 0;
      e.stamp_ptr = stamp_ptr;
      return &e;
    }
  }
  if (add) g_dxs3_full++;
  return 0;
}

typedef DWORD(__stdcall* DxsSetFn)(DWORD, DWORD, DWORD);
static DWORD DxsSet(DWORD orig, DWORD bytes, DWORD self, DWORD h, DWORD value) {
  BYTE before[64];
  DWORD sh = 0, stamp_ptr = 0, pre = 0;
  bool tracked = false;
  __try {
    if (((*reinterpret_cast<const DWORD*>(self + 4) | h) & 0x80000003) ==
        0x80000003) {
      sh = ~h;
      stamp_ptr = *reinterpret_cast<const DWORD*>(sh + 8);
      pre = *reinterpret_cast<const DWORD*>(stamp_ptr);
      memcpy(before, *reinterpret_cast<void* const*>(sh), bytes);
      tracked = true;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_dxs3_faults++;
    tracked = false;
  }
  DWORD r = reinterpret_cast<DxsSetFn>(orig)(self, h, value);
  g_dxs3_sets_win++;
  g_dxs3_sets++;
  if (!tracked) {
    g_dxs3_untracked_win++;
    g_dxs3_untracked++;
    return r;
  }
  __try {
    DWORD post = *reinterpret_cast<const DWORD*>(stamp_ptr);
    bool same = memcmp(before, *reinterpret_cast<void* const*>(sh), bytes) == 0;
    DxsEntry* e = DxsFind(stamp_ptr, true);
    if (e) {
      if (pre != e->seen) e->real = pre;  // a write we did not see
      if (!same) e->real = post;
      e->seen = post;
    }
    if (same) {
      g_dxs3_same_win++;
      g_dxs3_same++;
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_dxs3_faults++;
  }
  return r;
}
static DWORD __stdcall DxSetVector(DWORD self, DWORD h, DWORD v) {
  return DxsSet(g_dxs3_orig_vec, 16, self, h, v);
}
static DWORD __stdcall DxSetMatrix(DWORD self, DWORD h, DWORD m) {
  return DxsSet(g_dxs3_orig_mat, 64, self, h, m);
}

// For a run with changed inputs: true if every changed input was only set
// again to the value it had at the pass's last run (see above).
static bool DxsOnlyRepeats(DWORD self, DWORD assignment) {
  __try {
    WORD n = *reinterpret_cast<const WORD*>(assignment + 0x4A);
    DWORD inputs = *reinterpret_cast<const DWORD*>(assignment + 0x30);
    DWORD last = *reinterpret_cast<const DWORD*>(self + 0x38);
    for (WORD i = 0; i < n; i++) {
      DWORD handle = *reinterpret_cast<const DWORD*>(inputs + i * 0x18 + 4);
      DWORD stamp_ptr = *reinterpret_cast<const DWORD*>(handle + 8);
      DWORD stamp = *reinterpret_cast<const DWORD*>(stamp_ptr);
      if (!(last < stamp)) continue;
      const DxsEntry* e = DxsFind(stamp_ptr, false);
      if (!e || stamp != e->seen || last < e->real) return false;
    }
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    g_dxs3_faults++;
    return false;
  }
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

// Runs D3DX's EvaluatePreShader, comparing the outputs before and after if
// 'collected' (DxShadowCollect succeeded). Returns false on a difference.
static bool DxEvalChecked(DWORD self, DWORD unused, DWORD block,
                          DWORD assignment, bool collected, bool report) {
  reinterpret_cast<DxEvalFn>(g_dxk_orig)(self, unused, block, assignment);
  return !collected || DxShadowCompare(block, assignment, report);
}

static DWORD __fastcall DxEvalPre(DWORD self, DWORD unused, DWORD block,
                                  DWORD assignment) {
  unsigned __int64 t_in = __rdtsc();
  int changed = DxPreInputsChanged(self, assignment);
  g_dxk_evals_win++;
  if (changed == 0) g_dxk_unchanged_win++;
  if (changed == -1 && g_dxp_ok) g_dxp_win[kDxEvalPreConst].calls++;
  if (changed == -2) g_dxp_eval_faults++;

  // v1.19.14: skip, or run with a check.
  if (changed == 0 && g_dxk_active && !g_dxk_off) {
    bool check = g_d3dx_preskip == 2 || (++g_dxk_seen % kDxkCheckEvery) == 0;
    if (!check) {
      g_dxk_skipped_win++;
      g_dxk_skipped++;
      unsigned __int64 dt = __rdtsc() - t_in;
      g_dxk_cycles_win += dt;
      if (g_dxp_ok) {
        g_dxp_win[kDxEvalPre].calls++;
        g_dxp_win[kDxEvalPre].same++;
        g_dxp_win[kDxEvalPre].cycles += dt;
      }
      return 0;
    }
    bool collected = DxShadowCollect(block, assignment);
    bool same = DxEvalChecked(self, unused, block, assignment, collected, true);
    if (collected) {  // a run whose outputs could not be read is not a check
      g_dxk_checks_win++;
      g_dxk_checks++;
    }
    if (!same) {
      g_dxk_diff_win++;
      g_dxk_diffs++;
      g_dxk_off = true;
      Log(g_log,
          "# D3DX preshader skip: OFF for this session - a checked run "
          "changed its outputs (see the DIFFERENCE line above)\n");
    }
    unsigned __int64 dt = __rdtsc() - t_in;
    g_dxk_cycles_win += dt;
    if (g_dxp_ok) {
      g_dxp_win[kDxEvalPre].calls++;
      g_dxp_win[kDxEvalPre].same++;
      g_dxp_win[kDxEvalPre].cycles += dt;
    }
    return 0;
  }

  // v1.19.13: shadow (measurement), when the skip is not running.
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
  // v1.19.18: would this run be skippable if repeated sets were dropped?
  bool step3 = false;
  if (g_dxs3_ok && changed > 0) {
    g_dxs3_changed_runs++;
    step3 = DxsOnlyRepeats(self, assignment);
  }
  unsigned __int64 t0 = __rdtsc();
  DWORD r =
      reinterpret_cast<DxEvalFn>(g_dxk_orig)(self, unused, block, assignment);
  if (step3) {
    g_dxs3_runs_win++;
    g_dxs3_runs++;
    g_dxs3_cycles_win += __rdtsc() - t0;
  }
  if (g_dxp_ok) {
    if (changed == 0) g_dxp_win[kDxEvalPre].same++;
    DxAccount(kDxEvalPre, t0, 0);
  }
  if (shadow || control) {
    unsigned __int64 t1 = __rdtsc();
    if (shadow) {
      g_dxs_checked++;
      if (DxShadowCompare(block, assignment, true)) {
        g_dxs_identical++;
        if (g_dxp_ok) g_dxp_win[kDxPreShadow].same++;
      } else {
        g_dxs_diff++;
      }
    } else {
      g_dxs_ctl_checked++;
      if (DxShadowCompare(block, assignment, false)) {
        if (g_dxp_ok) g_dxp_win[kDxPreControl].same++;
      } else {
        g_dxs_ctl_diff++;
      }
    }
    if (g_dxp_ok) {
      // Statistic time = the shadow's own cost (copy + compare).
      DxStat& st = g_dxp_win[shadow ? kDxPreShadow : kDxPreControl];
      st.calls++;
      st.cycles += ts + (__rdtsc() - t1);
    }
  }
  g_dxk_cycles_win += __rdtsc() - t_in;
  return r;
}

// Checks d3dx9_37.dll and builds the trampoline (before threads are
// suspended). Returns false, with a reason in the log, if anything differs.
static bool DxPreSkipPrepare(void) {
  BYTE* dx = reinterpret_cast<BYTE*>(GetModuleHandleA("d3dx9_37.dll"));
  if (!dx) {
    Log(g_log, "# D3DX preshader hook: d3dx9_37.dll not loaded - off\n");
    return false;
  }
  PIMAGE_NT_HEADERS nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
      dx + (reinterpret_cast<PIMAGE_DOS_HEADER>(dx))->e_lfanew);
  if (nt->OptionalHeader.SizeOfImage != kDxImageSize) {
    Log(g_log, "# D3DX preshader hook: d3dx9_37.dll size differs - off\n");
    return false;
  }
  g_dxk_base = reinterpret_cast<DWORD>(dx);
  g_dxp_base = g_dxk_base;  // used by DxShadowCollect's range check
  if (!BytesMatch(g_dxk_base + kDxRvaEvalPre, kSigHotPatch, 5)) {
    Log(g_log, "# D3DX preshader hook: entry bytes differ - off\n");
    return false;
  }
  g_dxk_orig = MakeTrampoline(g_dxk_base + kDxRvaEvalPre, 5);
  if (!g_dxk_orig) {
    Log(g_log, "# D3DX preshader hook: no memory for the trampoline - off\n");
    return false;
  }
  g_dxk_active = g_d3dx_preskip != 0;
  // v1.19.18: SetVector / SetMatrix measurement (method-table entries).
  if (g_d3dx_setm) {
    const DWORD* vt = reinterpret_cast<const DWORD*>(g_dxk_base + kDxRvaVtable);
    if (g_dxp_ok) {
      Log(g_log, "# D3DX set measurement: needs D3DXProfile=0 - off\n");
    } else if (vt[kDxIdxSetVector] != g_dxk_base + kDxRvaSetVector ||
               vt[kDxIdxSetMatrix] != g_dxk_base + kDxRvaSetMatrix) {
      Log(g_log, "# D3DX set measurement: method table differs - off\n");
    } else {
      g_dxs3_orig_vec = vt[kDxIdxSetVector];
      g_dxs3_orig_mat = vt[kDxIdxSetMatrix];
      g_dxs3_ok = true;
    }
  }
  return true;
}

// Writes the entry jump (threads suspended).
static bool DxPreSkipPatch(void) {
  bool ok = WriteJump(g_dxk_base + kDxRvaEvalPre, 5,
                      reinterpret_cast<DWORD>(&DxEvalPre));
  if (ok && g_dxs3_ok) {  // v1.19.18
    DWORD* vt = reinterpret_cast<DWORD*>(g_dxk_base + kDxRvaVtable);
    DWORD old;
    if (!VirtualProtect(vt, 79 * 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    vt[kDxIdxSetVector] = reinterpret_cast<DWORD>(&DxSetVector);
    vt[kDxIdxSetMatrix] = reinterpret_cast<DWORD>(&DxSetMatrix);
    VirtualProtect(vt, 79 * 4, old, &old);
  }
  return ok;
}

// Once per second on the game thread (from FlushWindow): one row in
// X3Perf-preskip.log, the A/B switch, and every 60 s the session totals of
// the skip and the shadow in X3Perf.log.
static void DxPreSkipTick(ULONGLONG now, double objects_avg) {
  if (!g_dxk_ok) return;
  if (g_dxk_log) {
    double per_frame_ms =
        (g_frames && g_tsc_per_ms > 0) ? 1.0 / (g_tsc_per_ms * g_frames) : 0.0;
    fprintf(
        g_dxk_log,
        "%.1f,%lu,%.0f,%d,%lu,%lu,%lu,%lu,%lu,%.4f,%lu,%lu,%lu,%lu,%.4f\n",
        (now - g_start_tick) / 1000.0, g_frames, objects_avg,
        g_dxk_active && !g_dxk_off ? 1 : 0, g_dxk_evals_win,
        g_dxk_unchanged_win, g_dxk_skipped_win, g_dxk_checks_win,
        g_dxk_diff_win, static_cast<double>(g_dxk_cycles_win) * per_frame_ms,
        g_dxs3_sets_win, g_dxs3_same_win, g_dxs3_untracked_win, g_dxs3_runs_win,
        static_cast<double>(g_dxs3_cycles_win) * per_frame_ms);
    fflush(g_dxk_log);
  }
  g_dxk_evals_win = g_dxk_unchanged_win = g_dxk_skipped_win = 0;
  g_dxk_checks_win = g_dxk_diff_win = 0;
  g_dxk_cycles_win = 0;
  g_dxs3_sets_win = g_dxs3_same_win = g_dxs3_untracked_win = 0;
  g_dxs3_runs_win = 0;
  g_dxs3_cycles_win = 0;
  if (g_d3dx_preskip && g_d3dx_preskip_ab > 0) {
    if (!g_dxk_phase_start) g_dxk_phase_start = now;
    if (now - g_dxk_phase_start >=
        static_cast<ULONGLONG>(g_d3dx_preskip_ab) * 1000) {
      g_dxk_phase_start = now;
      g_dxk_active = !g_dxk_active;
    }
  }
  if (now - g_dxk_last_log < 60000) return;
  g_dxk_last_log = now;
  if (g_d3dx_preskip)
    Log(g_log,
        "# D3DX preshader skip at %.1f s: %s, skipped %lu, checked %lu, "
        "differences %lu\n",
        (now - g_start_tick) / 1000.0,
        g_dxk_off      ? "OFF (difference)"
        : g_dxk_active ? "on"
                       : "off (A/B phase)",
        g_dxk_skipped, g_dxk_checks, g_dxk_diffs);
  if (g_dxs3_ok)  // v1.19.18
    Log(g_log,
        "# D3DX set measurement at %.1f s: SetVector/SetMatrix calls %lu, same "
        "value %lu, untracked %lu, table full %lu, faults %lu; preshader runs "
        "with changed inputs %lu, of which only repeated sets %lu\n",
        (now - g_start_tick) / 1000.0, g_dxs3_sets, g_dxs3_same,
        g_dxs3_untracked, g_dxs3_full, g_dxs3_faults, g_dxs3_changed_runs,
        g_dxs3_runs);
  if (g_d3dx_preshadow)
    Log(g_log,
        "# D3DX preshader shadow at %.1f s: unchanged-input runs checked %lu, "
        "identical %lu, DIFFERENT %lu; changed-input runs checked %lu, "
        "different %lu; too big %lu, faults %lu, largest output %lu bytes\n",
        (now - g_start_tick) / 1000.0, g_dxs_checked, g_dxs_identical,
        g_dxs_diff, g_dxs_ctl_checked, g_dxs_ctl_diff, g_dxs_too_big,
        g_dxs_faults, g_dxs_bytes_max);
}
