// X3Perf - src/d3dx_cache.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). D3DX lookup cache (v1.19.10, D3DXCache): remembers the
// answers of three D3DX effect lookups the game repeats on every draw.
// Not a standalone file: it relies on the declarations of the files included
// before it.
//
// What the game does (1.19.9 profile: 848 effect draws per battle frame):
//   - its helper 0x4B9330 calls GetParameterByName(effect, 0, "g_TexMatrix")
//     and IsParameterUsed(effect, parameter, current technique) on every draw;
//   - the mesh draw function 0x4C0370 calls GetTechniqueByName(effect, name)
//     on every draw.
// An effect's parameter and technique handles, and whether a parameter is used
// by a technique, are fixed when the effect is compiled, so the answers do not
// change for the effect's lifetime.
//
// HOOK CONTRACT (v1.19.10; tables enlarged in v1.19.11)
// - Method-table entries 2 (Release), 9 (GetParameterByName),
//   13 (GetTechniqueByName) and 62 (IsParameterUsed) of d3dx9_37.dll's CEffect
//   point at wrappers with the same __stdcall signature (or, with
//   D3DXProfile=1, the profile's wrappers call these wrappers).
// - A lookup is answered from the cache when the effect, parent handle and the
//   full name (or parameter and technique) match; otherwise D3DX answers and
//   the result is stored. Names longer than 47 characters are not cached.
// - Check: every 64th answer from the cache (every one with D3DXCache=2) is
//   also asked of D3DX and compared. Any difference turns the cache off for
//   the session and is logged. D3DX's answer is always the one returned then.
// - Release: when an effect's reference count reaches zero, its entries are
//   removed, so a new effect at the same address starts empty.
// - Entries are checked against the game's d3dx9_37.dll before patching (same
//   checks as the profile); any difference turns the cache off.

constexpr DWORD kDxRvaRelease = 0x0023EDFF;   // CEffect::Release
constexpr DWORD kDxRvaGetParam = 0x00241FBD;  // CEffect::GetParameterByName
constexpr DWORD kDxRvaGetTech = 0x0023F373;   // CEffect::GetTechniqueByName
constexpr DWORD kDxRvaIsUsed = 0x00240603;    // CEffect::IsParameterUsed
constexpr int kDxIdxRelease = 2;
constexpr int kDxIdxGetParam = 9;
constexpr int kDxIdxGetTech = 13;
constexpr int kDxIdxIsUsed = 62;
constexpr int kDxcNameChars = 48;
// v1.19.11: 8,192 slots, up to 32 probes (1.19.10 had 1,024 and 8: the
// game uses one effect per material, ~1,300 entries by a battle, so lookups
// found no free slot: "table full" 1.7 million in a 5-minute test).
constexpr int kDxcSlots = 8192;  // power of two
constexpr int kDxcProbes = 32;

struct DxcName {
  DWORD effect;  // 0 = empty
  DWORD kind;    // 1 = parameter, 2 = technique
  DWORD parent;
  DWORD hash;
  DWORD result;
  char name[kDxcNameChars];
};
struct DxcUsed {
  DWORD effect;  // 0 = empty
  DWORD param;
  DWORD tech;
  DWORD result;
};
static DxcName g_dxc_names[kDxcSlots];
static DxcUsed g_dxc_used[kDxcSlots];

static int g_d3dx_cache;         // 0 off, 1 on (check every 64th), 2 check all
static bool g_dxc_ok;            // installed
static volatile bool g_dxc_off;  // turned off after a mismatch
static DWORD g_dxc_base;
static DWORD g_dxc_orig_release, g_dxc_orig_get_param, g_dxc_orig_get_tech,
    g_dxc_orig_is_used;
// Session totals (written every 60 s).
static DWORD g_dxc_lookups, g_dxc_hits, g_dxc_misses, g_dxc_uncached,
    g_dxc_checks, g_dxc_mismatches, g_dxc_purged, g_dxc_full, g_dxc_seq;
static DWORD g_dxc_name_entries, g_dxc_used_entries;  // v1.19.11: table fill
static ULONGLONG g_dxc_last_log;

typedef DWORD(__stdcall* DxcFn1)(DWORD);
typedef DWORD(__stdcall* DxcFn2)(DWORD, DWORD);
typedef DWORD(__stdcall* DxcFn3)(DWORD, DWORD, DWORD);

// FNV-1a of the name; 0 if it is too long to cache.
static DWORD DxcHashName(const char* s, size_t* len) {
  DWORD h = 2166136261u;
  size_t n = 0;
  for (; s[n]; n++) {
    if (n + 1 >= static_cast<size_t>(kDxcNameChars)) return 0;
    h = (h ^ static_cast<BYTE>(s[n])) * 16777619u;
  }
  *len = n;
  return h | 1;
}

static bool DxcCheckNow(void) {
  return g_d3dx_cache == 2 || (++g_dxc_seq & 63) == 0;
}

static void DxcMismatch(const char* what, DWORD effect, DWORD cached,
                        DWORD real) {
  g_dxc_mismatches++;
  g_dxc_off = true;
  Log(g_log,
      "# D3DX cache: %s mismatch (effect %08lX: cached %08lX, D3DX %08lX) - "
      "cache off for this session\n",
      what, effect, cached, real);
}

// Shared by GetParameterByName (kind 1) and GetTechniqueByName (kind 2).
static DWORD DxcNameLookup(DWORD kind, DWORD self, DWORD parent,
                           const char* name,
                           DWORD (*ask)(DWORD, DWORD, DWORD)) {
  size_t len = 0;
  DWORD hash = (g_dxc_off || !name) ? 0 : DxcHashName(name, &len);
  if (!hash) {
    g_dxc_uncached++;
    return ask(self, parent, reinterpret_cast<DWORD>(name));
  }
  g_dxc_lookups++;
  DWORD h = (hash ^ (self * 2654435761u) ^ (parent * 40503u) ^ kind) &
            (kDxcSlots - 1);
  for (int probe = 0; probe < kDxcProbes; probe++) {
    DxcName& e = g_dxc_names[(h + probe) & (kDxcSlots - 1)];
    if (e.effect == 0) {
      DWORD r = ask(self, parent, reinterpret_cast<DWORD>(name));
      e.effect = self;
      e.kind = kind;
      e.parent = parent;
      e.hash = hash;
      e.result = r;
      memcpy(e.name, name, len + 1);
      g_dxc_misses++;
      g_dxc_name_entries++;
      return r;
    }
    if (e.effect == self && e.kind == kind && e.parent == parent &&
        e.hash == hash && strcmp(e.name, name) == 0) {
      if (DxcCheckNow()) {
        g_dxc_checks++;
        DWORD r = ask(self, parent, reinterpret_cast<DWORD>(name));
        if (r != e.result) {
          DxcMismatch(kind == 1 ? "GetParameterByName" : "GetTechniqueByName",
                      self, e.result, r);
          return r;
        }
      }
      g_dxc_hits++;
      return e.result;
    }
  }
  g_dxc_full++;  // all probed slots taken: ask D3DX, do not store
  return ask(self, parent, reinterpret_cast<DWORD>(name));
}

static DWORD AskGetParam(DWORD self, DWORD parent, DWORD name) {
  return reinterpret_cast<DxcFn3>(g_dxc_orig_get_param)(self, parent, name);
}
static DWORD AskGetTech(DWORD self, DWORD /*parent*/, DWORD name) {
  return reinterpret_cast<DxcFn2>(g_dxc_orig_get_tech)(self, name);
}

static DWORD __stdcall DxcGetParam(DWORD self, DWORD parent, DWORD name) {
  return DxcNameLookup(1, self, parent, reinterpret_cast<const char*>(name),
                       &AskGetParam);
}
static DWORD __stdcall DxcGetTech(DWORD self, DWORD name) {
  return DxcNameLookup(2, self, 0, reinterpret_cast<const char*>(name),
                       &AskGetTech);
}

static DWORD __stdcall DxcIsUsed(DWORD self, DWORD param, DWORD tech) {
  DxcFn3 ask = reinterpret_cast<DxcFn3>(g_dxc_orig_is_used);
  if (g_dxc_off || !self) {
    g_dxc_uncached++;
    return ask(self, param, tech);
  }
  g_dxc_lookups++;
  DWORD h = ((self * 2654435761u) ^ (param * 40503u) ^ (tech * 69069u)) &
            (kDxcSlots - 1);
  for (int probe = 0; probe < kDxcProbes; probe++) {
    DxcUsed& e = g_dxc_used[(h + probe) & (kDxcSlots - 1)];
    if (e.effect == 0) {
      DWORD r = ask(self, param, tech);
      e.effect = self;
      e.param = param;
      e.tech = tech;
      e.result = r;
      g_dxc_misses++;
      g_dxc_used_entries++;
      return r;
    }
    if (e.effect == self && e.param == param && e.tech == tech) {
      if (DxcCheckNow()) {
        g_dxc_checks++;
        DWORD r = ask(self, param, tech);
        if (r != e.result) {
          DxcMismatch("IsParameterUsed", self, e.result, r);
          return r;
        }
      }
      g_dxc_hits++;
      return e.result;
    }
  }
  g_dxc_full++;
  return ask(self, param, tech);
}

// Removes every entry of an effect (its reference count reached zero). The
// tables use open addressing, so they are rebuilt without the effect's entries.
static void DxcPurge(DWORD self) {
  static DxcName names[kDxcSlots];
  static DxcUsed used[kDxcSlots];
  memcpy(names, g_dxc_names, sizeof(names));
  memcpy(used, g_dxc_used, sizeof(used));
  memset(g_dxc_names, 0, sizeof(g_dxc_names));
  memset(g_dxc_used, 0, sizeof(g_dxc_used));
  g_dxc_name_entries = g_dxc_used_entries = 0;
  for (int i = 0; i < kDxcSlots; i++) {
    const DxcName& e = names[i];
    if (e.effect && e.effect != self) {
      DWORD h =
          (e.hash ^ (e.effect * 2654435761u) ^ (e.parent * 40503u) ^ e.kind) &
          (kDxcSlots - 1);
      for (int probe = 0; probe < kDxcProbes; probe++) {
        DxcName& d = g_dxc_names[(h + probe) & (kDxcSlots - 1)];
        if (d.effect == 0) {
          d = e;
          g_dxc_name_entries++;
          break;
        }
      }
    }
    const DxcUsed& u = used[i];
    if (u.effect && u.effect != self) {
      DWORD h =
          ((u.effect * 2654435761u) ^ (u.param * 40503u) ^ (u.tech * 69069u)) &
          (kDxcSlots - 1);
      for (int probe = 0; probe < kDxcProbes; probe++) {
        DxcUsed& d = g_dxc_used[(h + probe) & (kDxcSlots - 1)];
        if (d.effect == 0) {
          d = u;
          g_dxc_used_entries++;
          break;
        }
      }
    }
  }
  g_dxc_purged++;
}

static DWORD __stdcall DxcRelease(DWORD self) {
  DWORD r = reinterpret_cast<DxcFn1>(g_dxc_orig_release)(self);
  if (r == 0) DxcPurge(self);
  return r;
}

// Checks the four method-table entries and remembers the originals (before
// threads are suspended). Run after DxProfPrepare.
static bool DxCachePrepare(void) {
  BYTE* dx = reinterpret_cast<BYTE*>(GetModuleHandleA("d3dx9_37.dll"));
  if (!dx) {
    Log(g_log, "# D3DX cache: d3dx9_37.dll not loaded - off\n");
    return false;
  }
  PIMAGE_NT_HEADERS nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
      dx + (reinterpret_cast<PIMAGE_DOS_HEADER>(dx))->e_lfanew);
  if (nt->OptionalHeader.SizeOfImage != kDxImageSize) {
    Log(g_log, "# D3DX cache: d3dx9_37.dll size differs - off\n");
    return false;
  }
  g_dxc_base = reinterpret_cast<DWORD>(dx);
  const DWORD* vt = reinterpret_cast<const DWORD*>(g_dxc_base + kDxRvaVtable);
  if (vt[kDxIdxRelease] != g_dxc_base + kDxRvaRelease ||
      vt[kDxIdxGetParam] != g_dxc_base + kDxRvaGetParam ||
      vt[kDxIdxGetTech] != g_dxc_base + kDxRvaGetTech ||
      vt[kDxIdxIsUsed] != g_dxc_base + kDxRvaIsUsed) {
    Log(g_log, "# D3DX cache: method table differs - off\n");
    return false;
  }
  g_dxc_orig_release = vt[kDxIdxRelease];
  g_dxc_orig_get_param = vt[kDxIdxGetParam];
  g_dxc_orig_get_tech = vt[kDxIdxGetTech];
  g_dxc_orig_is_used = vt[kDxIdxIsUsed];
  // With the profile on, its wrappers call the cache instead of D3DX.
  if (g_dxp_ok) {
    for (int k = 0; k < kDxNumMethods; k++) {
      if (kDxMethods[k].index == kDxIdxGetParam)
        g_dxp_orig[k] = reinterpret_cast<DWORD>(&DxcGetParam);
      if (kDxMethods[k].index == kDxIdxGetTech)
        g_dxp_orig[k] = reinterpret_cast<DWORD>(&DxcGetTech);
      if (kDxMethods[k].index == kDxIdxIsUsed)
        g_dxp_orig[k] = reinterpret_cast<DWORD>(&DxcIsUsed);
    }
  }
  return true;
}

// Writes the method-table entries (threads suspended). Run after DxProfPatch:
// with the profile on, entries 9, 13 and 62 keep the profile's wrappers.
static bool DxCachePatch(void) {
  DWORD* vt = reinterpret_cast<DWORD*>(g_dxc_base + kDxRvaVtable);
  DWORD old;
  if (!VirtualProtect(vt, 79 * 4, PAGE_EXECUTE_READWRITE, &old)) return false;
  vt[kDxIdxRelease] = reinterpret_cast<DWORD>(&DxcRelease);
  if (!g_dxp_ok) {
    vt[kDxIdxGetParam] = reinterpret_cast<DWORD>(&DxcGetParam);
    vt[kDxIdxGetTech] = reinterpret_cast<DWORD>(&DxcGetTech);
    vt[kDxIdxIsUsed] = reinterpret_cast<DWORD>(&DxcIsUsed);
  }
  VirtualProtect(vt, 79 * 4, old, &old);
  return true;
}

// Every 60 s on the game thread (from FlushWindow): session totals.
static void DxCacheTick(ULONGLONG now) {
  if (!g_dxc_ok || now - g_dxc_last_log < 60000) return;
  g_dxc_last_log = now;
  Log(g_log,
      "# D3DX cache at %.1f s: %s, lookups %lu, hits %lu, misses %lu, "
      "uncached %lu, checks %lu, mismatches %lu, effects released %lu, "
      "table full %lu, entries %lu names + %lu used of %d each\n",
      (now - g_start_tick) / 1000.0, g_dxc_off ? "OFF (mismatch)" : "on",
      g_dxc_lookups, g_dxc_hits, g_dxc_misses, g_dxc_uncached, g_dxc_checks,
      g_dxc_mismatches, g_dxc_purged, g_dxc_full, g_dxc_name_entries,
      g_dxc_used_entries, kDxcSlots);
}
