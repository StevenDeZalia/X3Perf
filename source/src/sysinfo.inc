// X3Perf - src/sysinfo.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). System summary for the logs (SystemInfo): CPU name, memory per
// slot, graphics adapter and driver, display, Windows version and power state,
// read once at injection (SysInfoWrite) plus a once-a-minute power check
// (SysPowerTick), and the game's own graphics settings (SysGameTick, v1.19.28).
// Not a standalone file: it relies on the declarations of the files included
// before it.
//
// v1.19.20: so a tester's X3Perf.log says what it ran on without the tester
// having to report it. Only standard Windows calls on this computer; nothing is
// sent anywhere. Left out on purpose: computer and user names, serial numbers,
// memory manufacturer and part numbers, network addresses and folder paths.

static int g_sysinfo = 1;     // 0 off, 1 on (built-in default)
static char g_sys_line[480];  // one-line summary for the other logs

// ---------------------------------------------------------------------------
// CPU name (CPUID brand string; the core layout is in the frame-timing line)
// ---------------------------------------------------------------------------
static void SysCpuName(char* out, size_t n) {
  int r[4];
  __cpuid(r, static_cast<int>(0x80000000u));
  if (static_cast<unsigned>(r[0]) < 0x80000004u) {
    strncpy_s(out, n, "not reported", _TRUNCATE);
    return;
  }
  char b[49];
  for (int i = 0; i < 3; i++) {
    __cpuid(r, static_cast<int>(0x80000002u) + i);
    memcpy(b + 16 * i, r, 16);
  }
  b[48] = 0;
  const char* p = b;
  while (*p == ' ') p++;
  strncpy_s(out, n, p, _TRUNCATE);
}

// ---------------------------------------------------------------------------
// Memory: the firmware's SMBIOS table, one type-17 entry per memory slot
// ---------------------------------------------------------------------------
static const char* SysMemForm(BYTE f) {
  switch (f) {
    case 0x09:
      return "DIMM";
    case 0x0B:
      return "soldered (row of chips)";
    case 0x0D:
      return "SODIMM";
    case 0x0F:
      return "FB-DIMM";
    case 0x0C:
      return "RIMM";
    case 0x05:
      return "chip";
    case 0x08:
      return "proprietary card";
    default:
      return "form not reported";
  }
}
static const char* SysMemType(BYTE t) {
  switch (t) {
    case 0x0F:
      return "SDRAM";
    case 0x12:
      return "DDR";
    case 0x13:
      return "DDR2";
    case 0x14:
      return "DDR2 FB-DIMM";
    case 0x18:
      return "DDR3";
    case 0x1A:
      return "DDR4";
    case 0x1B:
      return "LPDDR";
    case 0x1C:
      return "LPDDR2";
    case 0x1D:
      return "LPDDR3";
    case 0x1E:
      return "LPDDR4";
    case 0x22:
      return "DDR5";
    case 0x23:
      return "LPDDR5";
    default:
      return "type not reported";
  }
}
static DWORD SysGetWord(const BYTE* p) {
  WORD v;
  memcpy(&v, p, 2);
  return v;
}
static DWORD SysGetDword(const BYTE* p) {
  DWORD v;
  memcpy(&v, p, 4);
  return v;
}
// Copies SMBIOS string number idx (1-based) of the structure whose strings
// start at s (end = end of the table) as printable text.
static void SysSmbString(const BYTE* s, const BYTE* end, BYTE idx, char* out,
                         size_t n) {
  out[0] = 0;
  if (!idx) return;
  for (BYTE k = 1; s < end && *s; k++) {
    const BYTE* e = s;
    while (e < end && *e) e++;
    if (k == idx) {
      size_t m = 0;
      for (const BYTE* q = s; q < e && m + 1 < n; q++)
        out[m++] = (*q >= 0x20 && *q < 0x7F && *q != '"')
                       ? static_cast<char>(*q)
                       : '?';
      out[m] = 0;
      while (m > 0 && out[m - 1] == ' ') out[--m] = 0;
      return;
    }
    s = e + 1;
  }
}
// The channel letter or number in a slot label ("ChannelA-DIMM0",
// "CHANNEL B", "Channel_1"), or 0.
static char SysChannelOf(const char* label) {
  char up[64];
  size_t i = 0;
  for (; label[i] && i + 1 < sizeof(up); i++)
    up[i] = (label[i] >= 'a' && label[i] <= 'z')
                ? static_cast<char>(label[i] - 32)
                : label[i];
  up[i] = 0;
  const char* p = strstr(up, "CHANNEL");
  if (!p) return 0;
  p += 7;
  while (*p == ' ' || *p == '-' || *p == '_') p++;
  bool alnum = (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9');
  return alnum ? *p : 0;
}

// Writes the memory lines; fills type / speed / total for the summary line.
static void SysMemory(char* sum, size_t sum_n) {
  MEMORYSTATUSEX ms;
  ms.dwLength = sizeof(ms);
  DWORD total_mb = GlobalMemoryStatusEx(&ms)
                       ? static_cast<DWORD>(ms.ullTotalPhys / (1024 * 1024))
                       : 0;
  _snprintf_s(sum, sum_n, _TRUNCATE, "memory %lu MB", total_mb);
  const DWORD kRsmb = 0x52534D42u;  // 'RSMB': the SMBIOS table
  DWORD need = GetSystemFirmwareTable(kRsmb, 0, NULL, 0);
  if (need < 8 || need > (1u << 20)) {
    Log(g_log,
        "# system: memory %lu MB visible to Windows; slots not reported "
        "(no SMBIOS table)\n",
        total_mb);
    return;
  }
  std::vector<BYTE> buf(need);
  if (GetSystemFirmwareTable(kRsmb, 0, &buf[0], need) != need) {
    Log(g_log,
        "# system: memory %lu MB visible to Windows; slots not reported "
        "(SMBIOS read failed)\n",
        total_mb);
    return;
  }
  // RawSMBIOSData: calling method, major, minor, DMI revision, DWORD length.
  BYTE major = buf[1], minor = buf[2];
  DWORD len = SysGetDword(&buf[4]);
  if (len > need - 8) len = need - 8;
  const BYTE* p = &buf[8];
  const BYTE* end = p + len;
  int slots = 0, filled = 0;
  char chans[16];
  int nchan = 0;
  BYTE first_type = 0;
  DWORD first_conf = 0;
  char lines[16][200];
  int nlines = 0;
  while (p + 4 <= end) {
    BYTE type = p[0], slen = p[1];
    if (slen < 4 || p + slen > end) break;
    const BYTE* s = p + slen;
    const BYTE* q = s;
    while (q + 1 < end && !(q[0] == 0 && q[1] == 0)) q++;
    const BYTE* next = q + 2;
    if (type == 127) break;  // end of table
    if (type == 17 && slen >= 0x15) {
      slots++;
      DWORD size_w = SysGetWord(p + 0x0C);
      DWORD mb = 0;
      if (size_w == 0x7FFF && slen >= 0x20)
        mb = SysGetDword(p + 0x1C) & 0x7FFFFFFFu;
      else if (size_w != 0xFFFF && (size_w & 0x8000))
        mb = (size_w & 0x7FFF) / 1024;
      else if (size_w != 0xFFFF)
        mb = size_w;
      if (size_w != 0) {
        filled++;
        BYTE form = p[0x0E], mtype = p[0x12];
        char dev[48], bank[48];
        SysSmbString(s, end, p[0x10], dev, sizeof(dev));
        SysSmbString(s, end, p[0x11], bank, sizeof(bank));
        DWORD rated = slen >= 0x17 ? SysGetWord(p + 0x15) : 0;
        if (rated == 0xFFFF && slen >= 0x58) rated = SysGetDword(p + 0x54);
        DWORD conf = slen >= 0x22 ? SysGetWord(p + 0x20) : 0;
        if (conf == 0xFFFF && slen >= 0x5C) conf = SysGetDword(p + 0x58);
        int rank = slen > 0x1B ? (p[0x1B] & 0x0F) : 0;
        if (!first_type) {
          first_type = mtype;
          first_conf = conf ? conf : rated;
        }
        char c = SysChannelOf(dev);
        if (!c) c = SysChannelOf(bank);
        if (c && !memchr(chans, c, nchan) && nchan < 16) chans[nchan++] = c;
        if (nlines < 16) {
          char rank_s[24], rated_s[24], conf_s[24];
          if (rank)
            _snprintf_s(rank_s, sizeof(rank_s), _TRUNCATE, "rank %d", rank);
          else
            strncpy_s(rank_s, sizeof(rank_s), "rank not reported", _TRUNCATE);
          if (rated)
            _snprintf_s(rated_s, sizeof(rated_s), _TRUNCATE, "%lu MT/s", rated);
          else
            strncpy_s(rated_s, sizeof(rated_s), "not reported", _TRUNCATE);
          if (conf)
            _snprintf_s(conf_s, sizeof(conf_s), _TRUNCATE, "%lu MT/s", conf);
          else
            strncpy_s(conf_s, sizeof(conf_s), "not reported", _TRUNCATE);
          _snprintf_s(lines[nlines], sizeof(lines[nlines]), _TRUNCATE,
                      "# system: memory slot \"%s\" / \"%s\": %lu MB, %s, %s, "
                      "rated %s, running %s, %s\n",
                      dev, bank, mb, SysMemForm(form), SysMemType(mtype),
                      rated_s, conf_s, rank_s);
          nlines++;
        }
      }
    }
    p = next;
  }
  Log(g_log,
      "# system: memory %lu MB visible to Windows; SMBIOS %u.%u, %d of %d "
      "slots filled\n",
      total_mb, major, minor, filled, slots);
  for (int i = 0; i < nlines; i++) Log(g_log, "%s", lines[i]);
  if (nchan > 0)
    Log(g_log, "# system: memory channels (guess from slot labels): %d\n",
        nchan);
  else
    Log(g_log,
        "# system: memory channels: not in the slot labels (%d module%s)\n",
        filled, filled == 1 ? "" : "s");
  if (first_type)
    _snprintf_s(sum, sum_n, _TRUNCATE, "memory %lu MB %s %lu MT/s, %d module%s",
                total_mb, SysMemType(first_type), first_conf, filled,
                filled == 1 ? "" : "s");
}

// ---------------------------------------------------------------------------
// Graphics: Direct3D 9's adapter list (the API the game itself uses)
// ---------------------------------------------------------------------------
struct SysAdapterId {  // D3DADAPTER_IDENTIFIER9 (d3d9.h), plus spare room
  char driver[512];
  char description[512];
  char device_name[32];
  LARGE_INTEGER driver_version;
  DWORD vendor_id, device_id, subsys_id, revision;
  BYTE device_identifier[16];
  DWORD whql_level;
  BYTE spare[64];
};
typedef void*(WINAPI* SysCreate9Fn)(unsigned);
typedef unsigned(WINAPI* SysCountFn)(void*);
typedef long(WINAPI* SysIdFn)(void*, unsigned, DWORD, void*);
typedef unsigned long(WINAPI* SysReleaseFn)(void*);
// Fills up to max adapter identifiers. Returns the count, -1 if d3d9.dll or
// Direct3DCreate9 is missing, -2 on a fault.
static int SysGpuQuery(SysAdapterId* ids, int max) {
  HMODULE d9 = GetModuleHandleA("d3d9.dll");
  if (!d9) return -1;
  SysCreate9Fn create =
      reinterpret_cast<SysCreate9Fn>(GetProcAddress(d9, "Direct3DCreate9"));
  if (!create) return -1;
  int n = 0;
  __try {
    void* d3d = create(32);  // D3D_SDK_VERSION
    if (!d3d) return -1;
    void** vt = *reinterpret_cast<void***>(d3d);
    unsigned count = reinterpret_cast<SysCountFn>(vt[4])(d3d);
    for (unsigned a = 0; a < count && n < max; a++) {
      memset(&ids[n], 0, sizeof(ids[n]));
      if (reinterpret_cast<SysIdFn>(vt[5])(d3d, a, 0, &ids[n]) >= 0) n++;
    }
    reinterpret_cast<SysReleaseFn>(vt[2])(d3d);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return -2;
  }
  return n;
}
static void SysGraphics(char* sum, size_t sum_n) {
  static SysAdapterId ids[8];
  int n = SysGpuQuery(ids, 8);
  strncpy_s(sum, sum_n, "graphics not reported", _TRUNCATE);
  if (n <= 0) {
    Log(g_log, "# system: graphics adapter not reported (%s)\n",
        n == -2 ? "fault" : "Direct3D 9 not available");
    return;
  }
  int shown = 0;
  for (int i = 0; i < n; i++) {
    ids[i].description[sizeof(ids[i].description) - 1] = 0;
    ids[i].driver[sizeof(ids[i].driver) - 1] = 0;
    bool dup = false;  // one D3D9 adapter per display: skip repeats
    for (int k = 0; k < i && !dup; k++)
      dup = !strcmp(ids[k].description, ids[i].description) &&
            ids[k].driver_version.QuadPart == ids[i].driver_version.QuadPart;
    if (dup) continue;
    DWORD hi = static_cast<DWORD>(ids[i].driver_version.HighPart);
    DWORD lo = ids[i].driver_version.LowPart;
    Log(g_log,
        "# system: graphics adapter %d: \"%s\", vendor %04lX device %04lX, "
        "driver %s %lu.%lu.%lu.%lu\n",
        i, ids[i].description, ids[i].vendor_id, ids[i].device_id,
        ids[i].driver, hi >> 16, hi & 0xFFFF, lo >> 16, lo & 0xFFFF);
    if (!shown)
      _snprintf_s(sum, sum_n, _TRUNCATE,
                  "graphics \"%s\" driver %lu.%lu.%lu.%lu", ids[i].description,
                  hi >> 16, hi & 0xFFFF, lo >> 16, lo & 0xFFFF);
    shown++;
  }
  Log(g_log,
      "# system: (Direct3D 9 lists one adapter per display; a laptop's second "
      "graphics chip may not be listed even when the game runs on it)\n");
}

// ---------------------------------------------------------------------------
// Display: the game's window and the screen it is on. v1.19.21: read on the
// game thread (first once-a-second tick), from that thread's own windows; any
// owner allowed (1.19.20 skipped owned windows and missed X3TC's). If nothing
// is found, every window of the process is listed with the reason it was
// skipped (visible, owned, client size, class; no titles). v1.19.22: the
// line states the window size, title bar or not, and the screen mode, without
// guessing full screen or windowed.
// ---------------------------------------------------------------------------
struct SysWinFind {
  HWND best;
  long area;
  bool thread_only;  // false: any window of this process
};
static BOOL CALLBACK SysEnumWin(HWND h, LPARAM lp) {
  SysWinFind* f = reinterpret_cast<SysWinFind*>(lp);
  if (!f->thread_only) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
  }
  if (!IsWindowVisible(h)) return TRUE;
  RECT rc;
  if (!GetClientRect(h, &rc)) return TRUE;
  long area = (rc.right - rc.left) * (rc.bottom - rc.top);
  if (area > f->area) {
    f->area = area;
    f->best = h;
  }
  return TRUE;
}
// Lists up to 8 windows of this process and why none was taken.
static BOOL CALLBACK SysEnumDiag(HWND h, LPARAM lp) {
  int* n = reinterpret_cast<int*>(lp);
  DWORD pid = 0;
  DWORD tid = GetWindowThreadProcessId(h, &pid);
  if (pid != GetCurrentProcessId()) return TRUE;
  if (++*n > 8) return FALSE;
  RECT rc = {0, 0, 0, 0};
  GetClientRect(h, &rc);
  char cls[64];
  if (!GetClassNameA(h, cls, sizeof(cls))) cls[0] = 0;
  for (char* c = cls; *c; c++)
    if (*c < 0x20 || *c >= 0x7F || *c == '"') *c = '?';
  Log(g_log,
      "# system: display: process window %d: class \"%s\", %s, %s, client "
      "%ldx%ld, %s thread\n",
      *n, cls, IsWindowVisible(h) ? "visible" : "hidden",
      GetWindow(h, GW_OWNER) ? "owned" : "not owned", rc.right - rc.left,
      rc.bottom - rc.top, tid == GetCurrentThreadId() ? "game" : "other");
  return TRUE;
}
static void SysDisplay(void) {
  SysWinFind f = {NULL, 0, true};
  EnumThreadWindows(GetCurrentThreadId(), SysEnumWin,
                    reinterpret_cast<LPARAM>(&f));
  const char* found_by = "game thread's window";
  if (!f.best) {
    f.thread_only = false;
    EnumWindows(SysEnumWin, reinterpret_cast<LPARAM>(&f));
    found_by = "largest window of the process";
  }
  MONITORINFOEXA mi;
  memset(&mi, 0, sizeof(mi));
  mi.cbSize = sizeof(mi);
  bool have_mon = false;
  if (f.best) {
    HMONITOR mon = MonitorFromWindow(f.best, MONITOR_DEFAULTTONEAREST);
    have_mon = mon && GetMonitorInfoA(mon, reinterpret_cast<MONITORINFO*>(&mi));
  }
  DEVMODEA dm;
  memset(&dm, 0, sizeof(dm));
  dm.dmSize = sizeof(dm);
  BOOL have_mode = EnumDisplaySettingsA(have_mon ? mi.szDevice : NULL,
                                        ENUM_CURRENT_SETTINGS, &dm);
  char screen[64];
  if (have_mode)
    _snprintf_s(screen, sizeof(screen), _TRUNCATE, "%lux%lu at %lu Hz",
                dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
  else
    strncpy_s(screen, sizeof(screen), "not reported", _TRUNCATE);
  if (!f.best) {
    Log(g_log, "# system: display: game window not found; screen %s\n", screen);
    int n = 0;
    EnumWindows(SysEnumDiag, reinterpret_cast<LPARAM>(&n));
    if (n == 0) Log(g_log, "# system: display: the process has no windows\n");
    return;
  }
  // v1.19.22: facts only. 1.19.21 called X3's full-screen 1600x900 window
  // "borderless, not covering the screen": Windows 10/11 usually shows a
  // Direct3D 9 full-screen game as a frameless window at the game's
  // resolution and scales it up, so the desktop keeps its own mode and the
  // window alone cannot tell full screen from windowed.
  RECT cr;
  GetClientRect(f.best, &cr);
  LONG style = GetWindowLongA(f.best, GWL_STYLE);
  Log(g_log, "# system: display: game window %ldx%ld (%s), %s; screen %s\n",
      cr.right - cr.left, cr.bottom - cr.top, found_by,
      (style & WS_CAPTION) == WS_CAPTION ? "with title bar" : "no title bar",
      screen);
}

// ---------------------------------------------------------------------------
// Windows version (RtlGetVersion: GetVersionEx reports old versions to
// programs without a manifest) and the update revision from the registry
// ---------------------------------------------------------------------------
typedef LONG(WINAPI* SysRtlGetVersionFn)(OSVERSIONINFOW*);
#ifndef RRF_SUBKEY_WOW6464KEY
#define RRF_SUBKEY_WOW6464KEY 0x00010000
#endif
static void SysWindows(char* sum, size_t sum_n) {
  OSVERSIONINFOW v;
  memset(&v, 0, sizeof(v));
  v.dwOSVersionInfoSize = sizeof(v);
  HMODULE nt = GetModuleHandleA("ntdll.dll");
  SysRtlGetVersionFn rtl = nt ? reinterpret_cast<SysRtlGetVersionFn>(
                                    GetProcAddress(nt, "RtlGetVersion"))
                              : NULL;
  if (!rtl || rtl(&v) != 0) {
    Log(g_log, "# system: Windows version not reported\n");
    strncpy_s(sum, sum_n, "Windows not reported", _TRUNCATE);
    return;
  }
  const char* key = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
  DWORD ubr = 0, cb = sizeof(ubr);
  if (RegGetValueA(HKEY_LOCAL_MACHINE, key, "UBR",
                   RRF_RT_REG_DWORD | RRF_SUBKEY_WOW6464KEY, NULL, &ubr,
                   &cb) != ERROR_SUCCESS) {
    cb = sizeof(ubr);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, key, "UBR", RRF_RT_REG_DWORD, NULL,
                     &ubr, &cb) != ERROR_SUCCESS)
      ubr = 0;
  }
  char disp[32];
  cb = sizeof(disp);
  if (RegGetValueA(HKEY_LOCAL_MACHINE, key, "DisplayVersion",
                   RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, NULL, disp,
                   &cb) != ERROR_SUCCESS) {
    cb = sizeof(disp);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, key, "DisplayVersion", RRF_RT_REG_SZ,
                     NULL, disp, &cb) != ERROR_SUCCESS)
      disp[0] = 0;
  }
  const char* name = "Windows";
  if (v.dwMajorVersion == 10)
    name = v.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10";
  else if (v.dwMajorVersion == 6 && v.dwMinorVersion == 1)
    name = "Windows 7";
  else if (v.dwMajorVersion == 6 && v.dwMinorVersion >= 2)
    name = "Windows 8";
  Log(g_log, "# system: %s (%lu.%lu.%lu.%lu%s%s)\n", name, v.dwMajorVersion,
      v.dwMinorVersion, v.dwBuildNumber, ubr, disp[0] ? ", " : "", disp);
  _snprintf_s(sum, sum_n, _TRUNCATE, "%s build %lu.%lu", name, v.dwBuildNumber,
              ubr);
}

// ---------------------------------------------------------------------------
// Power: plugged in or on battery, the power plan (standard plans by name,
// any other plan only as "custom") and the Windows 10/11 power mode
// ---------------------------------------------------------------------------
typedef DWORD(WINAPI* SysGetSchemeFn)(HKEY, GUID**);
typedef DWORD(WINAPI* SysOverlayFn)(GUID*);
static SysGetSchemeFn g_sys_get_scheme;
static SysOverlayFn g_sys_overlay;
static bool g_sys_power_ok;
static char g_sys_power_last[200];
static ULONGLONG g_sys_power_checked;
struct SysGuidName {
  unsigned long d1;
  unsigned short d2, d3;
  BYTE d4[8];
  const char* name;
};
static const SysGuidName kSysPlans[] = {
    {0x381b4222,
     0xf694,
     0x41f0,
     {0x96, 0x85, 0xff, 0x5b, 0xb2, 0x60, 0xdf, 0x2e},
     "Balanced"},
    {0x8c5e7fda,
     0xe8bf,
     0x4a96,
     {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c},
     "High performance"},
    {0xa1841308,
     0x3541,
     0x4fab,
     {0xbc, 0x81, 0xf7, 0x15, 0x56, 0xf2, 0x0b, 0x4a},
     "Power saver"},
    {0xe9a42b02,
     0xd5df,
     0x448d,
     {0xaa, 0x00, 0x03, 0xf1, 0x47, 0x49, 0xeb, 0x61},
     "Ultimate performance"},
};
static const SysGuidName kSysModes[] = {
    {0x961cc777,
     0x2547,
     0x4f9d,
     {0x81, 0x74, 0x7d, 0x86, 0x18, 0x1b, 0x8a, 0x7a},
     "Best power efficiency"},
    {0x3af9b8d9,
     0x7c97,
     0x431d,
     {0xad, 0x78, 0x34, 0xa8, 0xbf, 0xea, 0x43, 0x9f},
     "Better battery"},
    {0x00000000, 0x0000, 0x0000, {0, 0, 0, 0, 0, 0, 0, 0}, "Balanced"},
    {0xded574b5,
     0x45a0,
     0x4f42,
     {0x87, 0x37, 0x46, 0x34, 0x5c, 0x09, 0xc2, 0x38},
     "Best performance"},
};
static const char* SysGuidLookup(const GUID& g, const SysGuidName* t, int n) {
  for (int i = 0; i < n; i++)
    if (g.Data1 == t[i].d1 && g.Data2 == t[i].d2 && g.Data3 == t[i].d3 &&
        !memcmp(g.Data4, t[i].d4, 8))
      return t[i].name;
  return NULL;
}
// Current power state as text (without the battery percentage, which is
// added when the line is written).
static void SysPowerState(char* out, size_t n, int* battery_pct) {
  SYSTEM_POWER_STATUS ps;
  const char* source = "power source not reported";
  const char* side = "";  // v1.19.21: which power-mode setting applies
  *battery_pct = -1;
  if (GetSystemPowerStatus(&ps)) {
    if (ps.BatteryFlag == 128)
      source = "no battery (desktop)";
    else if (ps.ACLineStatus == 1) {
      source = "plugged in";
      side = " (plugged-in setting)";
    } else if (ps.ACLineStatus == 0) {
      source = "on battery";
      side = " (on-battery setting)";
    }
    if (ps.BatteryFlag != 128 && ps.BatteryLifePercent <= 100)
      *battery_pct = ps.BatteryLifePercent;
  }
  char plan[48] = "plan not reported";
  if (g_sys_get_scheme) {
    GUID* g = NULL;
    if (g_sys_get_scheme(NULL, &g) == ERROR_SUCCESS && g) {
      const char* nm = SysGuidLookup(*g, kSysPlans, 4);
      _snprintf_s(plan, sizeof(plan), _TRUNCATE, "plan %s", nm ? nm : "custom");
      LocalFree(g);
    }
  }
  char mode[80] = "";
  if (g_sys_overlay) {
    GUID g;
    memset(&g, 0, sizeof(g));
    if (g_sys_overlay(&g) == ERROR_SUCCESS) {
      const char* nm = SysGuidLookup(g, kSysModes, 4);
      _snprintf_s(mode, sizeof(mode), _TRUNCATE, "; power mode %s%s",
                  nm ? nm : "other", side);
    }
  }
  _snprintf_s(out, n, _TRUNCATE, "%s; %s%s", source, plan, mode);
}
static void SysPowerLog(const char* when) {
  char st[200];
  int pct;
  SysPowerState(st, sizeof(st), &pct);
  strncpy_s(g_sys_power_last, sizeof(g_sys_power_last), st, _TRUNCATE);
  if (pct >= 0)
    Log(g_log, "# %s power: %s; battery %d%%\n", when, st, pct);
  else
    Log(g_log, "# %s power: %s\n", when, st);
}
// ---------------------------------------------------------------------------
// v1.19.28: the game's own graphics settings (the launcher's choices), so a
// tester's log says how the game was set up: resolution, full screen or
// window, texture and shader quality, the antialias and filter values, the
// five shader options, Automatic Quality Control and the detail level it sets.
// Read from the game state, where the game keeps the values it loaded from its
// registry key at start (0x4B7580 and the function after it); X3Perf reads
// memory only and never opens the registry. Logged on the first second and
// again whenever a setting changes; the detail level, which Automatic Quality
// Control moves in steps of 5 (0x4975B0), at most once every 10 s.
// The option bits are decoded as the game's own launcher dialog reads them when
// it fills its check boxes (0x4CCCB0 onwards), checked against launcher changes
// on the test laptop on 2026-12-23: VideoD3DFlags 0x1 antialiasing on (level
// at +0x758: 0-3 = 2x, 4x, 6x, 8x, as the device set-up at 0x4D8E20 uses it),
// 0x800000 Automatic Quality Control (without it the game holds the detail
// level at 100); VideoD3DFlags2 0x200 anisotropic filtering on (level at
// +0x75C: 0-3 = 2x, 4x, 8x, 16x), 0x80 glow on, 0x800 ship colour variations
// OFF, 0x1000 more dynamic lights OFF, 0x2000 "Disable Vertex Size
// Optimisation", 0x4000 "Use Alternative Video Playback" (the next check box in
// the dialog; not yet seen changed). 0x400 (high-quality bump maps OFF) and
// 0x100 (environment mapping OFF) come from the game's benchmark report and are
// not in the launcher. Window mode is bit 0x8000000 of VideoFlags.
// ---------------------------------------------------------------------------
static const DWORD kAddrGameState = 0x603064;  // pointer to the game state
static const DWORD kSysDetailEvery = 10000;    // ms between detail lines
static const DWORD kSysDetailMaxLines = 2000;  // per session
struct SysGameSet {
  DWORD flags, d3d, d3d2, tex, shader, aa, filter;
  DWORD w, h, mode;
  double aqc_low, aqc_high;
};
static bool g_sys_game_done;  // first settings line written
static SysGameSet g_sys_game_last;
static DWORD g_sys_detail_last = 0xFFFFFFFF;
static ULONGLONG g_sys_detail_at;
static DWORD g_sys_detail_lines;
// Reads the settings; false if the game state is not there yet (or unreadable).
static bool SysReadGameSet(SysGameSet* s, DWORD* detail) {
  memset(s, 0, sizeof(*s));
  __try {
    DWORD gs = GameDword(kAddrGameState);
    if (!gs) return false;
    s->flags = GameDword(gs);
    s->w = *reinterpret_cast<volatile WORD*>(gs + 0x10);
    s->h = *reinterpret_cast<volatile WORD*>(gs + 0x12);
    s->mode = *reinterpret_cast<volatile WORD*>(gs + 0x14);
    s->d3d = GameDword(gs + 0xFC);
    s->d3d2 = GameDword(gs + 0x100);
    s->tex = GameDword(gs + 0x74C);
    s->shader = GameDword(gs + 0x754);
    s->aa = GameDword(gs + 0x758);
    s->filter = GameDword(gs + 0x75C);
    s->aqc_low = *reinterpret_cast<volatile double*>(gs + 0x738);
    s->aqc_high = *reinterpret_cast<volatile double*>(gs + 0x740);
    *detail = GameDword(gs + 0x748);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
  return s->w != 0 && s->h != 0;
}
static const char* SysQuality(DWORD q, char* buf, size_t n) {
  if (q == 0) return "low";
  if (q == 1) return "medium";
  if (q == 2) return "high";
  _snprintf_s(buf, n, _TRUNCATE, "value %lu", q);
  return buf;
}
static const char* SysOnOff(bool on) { return on ? "on" : "off"; }
// "on, 4x" / "off (4x chosen)" for antialiasing and anisotropic filtering.
static const char* SysLevel(bool on, DWORD v, const int* x, char* buf,
                            size_t n) {
  if (v < 4)
    _snprintf_s(buf, n, _TRUNCATE, on ? "on, %dx" : "off (%dx chosen)", x[v]);
  else
    _snprintf_s(buf, n, _TRUNCATE, on ? "on, value %lu" : "off (value %lu)",
                v);
  return buf;
}
static void SysGameLog(const char* when, const SysGameSet& s, DWORD detail) {
  static const int kAaX[4] = {2, 4, 6, 8}, kAfX[4] = {2, 4, 8, 16};
  char tq[24], sq[24], aa[32], af[32];
  bool aqc = (s.d3d & 0x800000) != 0;
  Log(g_log,
      "# %s game settings: %lux%lu, %s; texture quality %s, shader quality "
      "%s; antialiasing %s; anisotropic filtering %s; glow %s, ship colour "
      "variations %s, more dynamic lights %s; disable vertex size "
      "optimisation %s, alternative video playback %s; Automatic Quality "
      "Control %s (lower %.0f fps, upper %.0f fps); detail level %lu of 100; "
      "not in the launcher: high-quality bump maps %s, environment mapping "
      "%s; raw VideoFlags %08lX VideoMode %lu VideoD3DFlags %08lX "
      "VideoD3DFlags2 %08lX\n",
      when, s.w, s.h, (s.flags & 0x8000000) ? "window" : "full screen",
      SysQuality(s.tex, tq, sizeof(tq)), SysQuality(s.shader, sq, sizeof(sq)),
      SysLevel((s.d3d & 0x1) != 0, s.aa, kAaX, aa, sizeof(aa)),
      SysLevel((s.d3d2 & 0x200) != 0, s.filter, kAfX, af, sizeof(af)),
      SysOnOff((s.d3d2 & 0x80) != 0), SysOnOff(!(s.d3d2 & 0x800)),
      SysOnOff(!(s.d3d2 & 0x1000)), SysOnOff((s.d3d2 & 0x2000) != 0),
      SysOnOff((s.d3d2 & 0x4000) != 0), SysOnOff(aqc), s.aqc_low, s.aqc_high,
      detail, SysOnOff(!(s.d3d2 & 0x400)), SysOnOff(!(s.d3d2 & 0x100)),
      s.flags, s.mode, s.d3d, s.d3d2);
}
// Once a second on the game thread (from SysPowerTick). Runs with SystemInfo=0
// too: the settings are the game's, not the computer's.
static void SysGameTick(ULONGLONG now) {
  SysGameSet s;
  DWORD detail = 0;
  if (!SysReadGameSet(&s, &detail)) return;
  char when[48];
  _snprintf_s(when, sizeof(when), _TRUNCATE, "at %.1f s,",
              (now - g_start_tick) / 1000.0);
  if (!g_sys_game_done) {
    g_sys_game_done = true;
    SysGameLog("system:", s, detail);
  } else if (memcmp(&s, &g_sys_game_last, sizeof(s)) != 0) {
    SysGameLog(when, s, detail);
  } else {
    if (detail != g_sys_detail_last &&
        now - g_sys_detail_at >= kSysDetailEvery &&
        g_sys_detail_lines < kSysDetailMaxLines) {
      g_sys_detail_lines++;
      Log(g_log, "# %s detail level %lu of 100%s\n", when, detail,
          g_sys_detail_lines == kSysDetailMaxLines
              ? " (last detail line this session)"
              : "");
      g_sys_detail_last = detail;
      g_sys_detail_at = now;
    }
    return;
  }
  g_sys_game_last = s;
  g_sys_detail_last = detail;
  g_sys_detail_at = now;
}

// Once a second on the game thread (from FlushWindow): the game settings
// (v1.19.28); the display line on the first call; once a minute, a power line
// only when the source, plan or mode changed.
static bool g_sys_display_done;
static void SysPowerTick(ULONGLONG now) {
  SysGameTick(now);  // v1.19.28
  if (!g_sys_power_ok) return;
  if (!g_sys_display_done) {  // v1.19.21: display line from the game thread
    g_sys_display_done = true;
    SysDisplay();
  }
  if (now - g_sys_power_checked < 60000) return;
  g_sys_power_checked = now;
  char st[200];
  int pct;
  SysPowerState(st, sizeof(st), &pct);
  if (strcmp(st, g_sys_power_last) == 0) return;
  char when[48];
  _snprintf_s(when, sizeof(when), _TRUNCATE, "at %.1f s,",
              (now - g_start_tick) / 1000.0);
  SysPowerLog(when);
}

// At injection (install thread): the full block in X3Perf.log and a one-line
// summary in the other logs.
static void SysInfoWrite(void) {
  if (!g_sysinfo) {
    Log(g_log, "# system: summary off (SystemInfo=0)\n");
    return;
  }
  Log(g_log,
      "# system summary (v1.19.28): read on this computer at injection; no "
      "names, serial numbers or folder paths\n");
  char win[64], cpu[64], mem[96], gpu[200];
  SysWindows(win, sizeof(win));
  SysCpuName(cpu, sizeof(cpu));
  Log(g_log,
      "# system: CPU \"%s\" (cores and P-/E-core layout in the frame-timing "
      "line)\n",
      cpu);
  SysMemory(mem, sizeof(mem));
  SysGraphics(gpu, sizeof(gpu));
  // v1.19.21: the display line follows from the game thread (SysPowerTick).
  HMODULE pp = LoadLibraryA("powrprof.dll");
  if (pp) {
    g_sys_get_scheme = reinterpret_cast<SysGetSchemeFn>(
        GetProcAddress(pp, "PowerGetActiveScheme"));
    g_sys_overlay = reinterpret_cast<SysOverlayFn>(
        GetProcAddress(pp, "PowerGetEffectiveOverlayScheme"));
  }
  SysPowerLog("system:");
  g_sys_power_ok = true;
  _snprintf_s(g_sys_line, sizeof(g_sys_line), _TRUNCATE,
              "# system: %s; CPU \"%s\"; %s; %s (details in X3Perf.log)\n", win,
              cpu, mem, gpu);
  FILE* others[] = {g_cmp_log, g_cache_log, g_col_log, g_shot_log,
                    g_xin_log, g_dxp_log,   g_dxk_log};
  for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
    Log(others[i], "%s", g_sys_line);
}
