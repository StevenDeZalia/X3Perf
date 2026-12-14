// X3Perf - src/d3dx_exports.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). D3DX import counters, the collide log line, export map and
// module list for the profiler. Not a standalone file: it relies on the
// declarations of the files included before it.

struct DxImp {
  char name[48];
  DWORD* slot;
  DWORD orig;
  volatile LONG calls;
  LONG last10;
};
static DxImp g_dx[32];
static int g_dx_n;
static BYTE* g_dx_stubs;
static int PrepareD3DXCounters(
    void)  // builds stubs; slots are written later (threads suspended)
{
  BYTE* exe = reinterpret_cast<BYTE*>(GetModuleHandleA(NULL));
  BYTE* dx = reinterpret_cast<BYTE*>(GetModuleHandleA("d3dx9_37.dll"));
  if (!exe || !dx) return 0;
  PIMAGE_NT_HEADERS ntx = reinterpret_cast<PIMAGE_NT_HEADERS>(
      dx + (reinterpret_cast<PIMAGE_DOS_HEADER>(dx))->e_lfanew);
  DWORD dx_end = reinterpret_cast<DWORD>(dx) + ntx->OptionalHeader.SizeOfImage;
  PIMAGE_NT_HEADERS nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
      exe + (reinterpret_cast<PIMAGE_DOS_HEADER>(exe))->e_lfanew);
  IMAGE_DATA_DIRECTORY dir =
      nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) return 0;
  g_dx_stubs = static_cast<BYTE*>(VirtualAlloc(
      NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (!g_dx_stubs) return 0;
  for (PIMAGE_IMPORT_DESCRIPTOR d =
           reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(exe + dir.VirtualAddress);
       d->Name; d++) {
    if (_stricmp(reinterpret_cast<const char*>(exe + d->Name),
                 "d3dx9_37.dll") != 0)
      continue;
    PIMAGE_THUNK_DATA32 names =
        reinterpret_cast<PIMAGE_THUNK_DATA32>(exe + d->OriginalFirstThunk);
    DWORD* iat = reinterpret_cast<DWORD*>(exe + d->FirstThunk);
    for (int i = 0; names[i].u1.AddressOfData && g_dx_n < 32; i++) {
      DWORD cur = iat[i];
      if (cur < reinterpret_cast<DWORD>(dx) || cur >= dx_end)
        continue;  // not pointing into d3dx9_37: leave it
      DxImp& m = g_dx[g_dx_n];
      if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32)
        _snprintf_s(m.name, sizeof(m.name), _TRUNCATE, "#%lu",
                    names[i].u1.Ordinal & 0xFFFF);
      else
        strncpy_s(m.name, sizeof(m.name),
                  reinterpret_cast<const char*>(
                      (reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(
                           exe + names[i].u1.AddressOfData))
                          ->Name),
                  _TRUNCATE);
      m.slot = &iat[i];
      m.orig = cur;
      m.calls = 0;
      BYTE* st = g_dx_stubs + g_dx_n * 16;  // lock inc [calls]; jmp [orig]
      st[0] = 0xF0;
      st[1] = 0xFF;
      st[2] = 0x05;
      *reinterpret_cast<DWORD*>(st + 3) = reinterpret_cast<DWORD>(&m.calls);
      st[7] = 0xFF;
      st[8] = 0x25;
      *reinterpret_cast<DWORD*>(st + 9) = reinterpret_cast<DWORD>(&m.orig);
      g_dx_n++;
    }
  }
  FlushInstructionCache(GetCurrentProcess(), g_dx_stubs, 4096);
  return g_dx_n;
}
// Points the game's d3dx9_37 import slots at the counting stubs (threads
// suspended).
static bool PatchD3DXSlots(void) {
  for (int k = 0; k < g_dx_n; k++) {
    DWORD old;
    if (!VirtualProtect(g_dx[k].slot, 4, PAGE_READWRITE, &old)) return false;
    InterlockedExchange(
        reinterpret_cast<volatile LONG*>(g_dx[k].slot),
        static_cast<LONG>(reinterpret_cast<DWORD>(g_dx_stubs + k * 16)));
    VirtualProtect(g_dx[k].slot, 4, old, &old);
  }
  return true;
}
static void ColLogTick(ULONGLONG now)  // main thread, from FlushWindow
{
  if (!g_col_log || now - g_col_last_log < 10000) return;
  double secs = (now - g_col_last_log) / 1000.0;
  g_col_last_log = now;
  char line[1200];
  size_t L = 0;
  L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, "%.1f,lists_max",
                   (now - g_start_tick) / 1000.0);
  for (int c = 0; c < 32; c++) {
    L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%lu",
                     g_col_class_max[c]);
    g_col_class_max[c] = 0;
  }
  fprintf(g_col_log, "%s\n", line);
  if (g_dx_n) {
    L = 0;
    L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE,
                     "%.1f,d3dx_calls_per_s", (now - g_start_tick) / 1000.0);
    for (int k = 0; k < g_dx_n; k++) {
      LONG c = InterlockedExchange(&g_dx[k].calls, 0);
      if (c)
        L += _snprintf_s(line + L, sizeof(line) - L, _TRUNCATE, ",%s=%.0f",
                         g_dx[k].name, c / secs);
    }
    fprintf(g_col_log, "%s\n", line);
  }
  fflush(g_col_log);
}

// v1.18: export tables of a few DLLs (to name profile addresses)
static void DumpExports(FILE* f, const char* mod_name) {
  HMODULE h = GetModuleHandleA(mod_name);
  if (!h || !f) {
    if (f) fprintf(f, "# %s: not loaded\n", mod_name);
    return;
  }
  __try {
    BYTE* b = reinterpret_cast<BYTE*>(h);
    PIMAGE_NT_HEADERS nt = reinterpret_cast<PIMAGE_NT_HEADERS>(
        b + (reinterpret_cast<PIMAGE_DOS_HEADER>(b))->e_lfanew);
    IMAGE_DATA_DIRECTORY dir =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress) {
      fprintf(f, "# %s: no exports\n", mod_name);
      return;
    }
    PIMAGE_EXPORT_DIRECTORY ed =
        reinterpret_cast<PIMAGE_EXPORT_DIRECTORY>(b + dir.VirtualAddress);
    DWORD* funcs = reinterpret_cast<DWORD*>(b + ed->AddressOfFunctions);
    DWORD* names = reinterpret_cast<DWORD*>(b + ed->AddressOfNames);
    WORD* ords = reinterpret_cast<WORD*>(b + ed->AddressOfNameOrdinals);
    fprintf(f, "# %s base %08lX size %08lX: %lu functions, %lu names\n",
            mod_name, reinterpret_cast<DWORD>(b),
            nt->OptionalHeader.SizeOfImage, ed->NumberOfFunctions,
            ed->NumberOfNames);
    for (DWORD i = 0; i < ed->NumberOfNames; i++) {
      DWORD rva = funcs[ords[i]];
      if (rva >= dir.VirtualAddress && rva < dir.VirtualAddress + dir.Size)
        continue;  // forwarder
      fprintf(f, "%s,%08lX,%s\n", mod_name, reinterpret_cast<DWORD>(b) + rva,
              reinterpret_cast<const char*>(b + names[i]));
    }
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    fprintf(f, "# %s: read failed\n", mod_name);
  }
}
static void PathNextToDll(char* out, size_t n, const char* name);
// Writes the export tables of the system DLLs the profile shows
// (X3Perf-exports.log), so sampled addresses can be given names.
static void WriteExportMap(void) {
  char path[MAX_PATH], name[64];
  strncpy_s(name, sizeof(name), "X3Perf-exports.log", _TRUNCATE);
  PathNextToDll(path, sizeof(path), name);
  FILE* f = _fsopen(path, "w", _SH_DENYWR);
  if (!f) return;
  const char* mods[] = {"ntdll.dll",    "kernelbase.dll", "kernel32.dll",
                        "d3dx9_37.dll", "d3d9.dll",       "msvcr80.dll",
                        "msvcr90.dll",  "msvcrt.dll",     "ucrtbase.dll",
                        "user32.dll",   "win32u.dll"};
  for (size_t i = 0; i < sizeof(mods) / sizeof(mods[0]); i++)
    DumpExports(f, mods[i]);
  fclose(f);
}

// v1.12: loaded modules (to name addresses in the profile)
static void LogModules(FILE* f) {
  if (!f) return;
  HANDLE snap = CreateToolhelp32Snapshot(
      TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
  if (snap == INVALID_HANDLE_VALUE) {
    fprintf(f, "# modules: snapshot failed\n");
    return;
  }
  MODULEENTRY32 me;
  me.dwSize = sizeof(me);
  for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
    fprintf(
        f, "# module %08lX-%08lX %s\n", reinterpret_cast<DWORD>(me.modBaseAddr),
        reinterpret_cast<DWORD>(me.modBaseAddr) + me.modBaseSize, me.szModule);
  CloseHandle(snap);
  fflush(f);
}
