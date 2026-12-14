// X3Perf - src/patching.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Patching helpers: BytesMatch, trampolines, WriteJump, thread
// suspension. Not a standalone file: it relies on the declarations of the files
// included before it.

// ---------------------------------------------------------------------------
// Patching helpers (unchanged from 1.0)
// ---------------------------------------------------------------------------
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n) {
  MEMORY_BASIC_INFORMATION mbi;
  if (!VirtualQuery(reinterpret_cast<void*>(addr), &mbi, sizeof(mbi)) ||
      mbi.State != MEM_COMMIT)
    return false;
  return memcmp(reinterpret_cast<const void*>(addr), sig, n) == 0;
}

static DWORD MakeTrampoline(DWORD addr, int steal) {
  BYTE* t = static_cast<BYTE*>(
      VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (!t) return 0;
  memcpy(t, reinterpret_cast<void*>(addr), steal);
  t[steal] = 0xE9;
  *reinterpret_cast<DWORD*>(t + steal + 1) =
      (addr + steal) - (reinterpret_cast<DWORD>(t) + steal + 5);
  FlushInstructionCache(GetCurrentProcess(), t, 32);
  return reinterpret_cast<DWORD>(t);
}

// v1.6: 0x48A890 starts "test byte [eax+18h],1 / je 0x48A8CB" (short jump): the
// trampoline re-creates the test and the jump with a 32-bit offset, then
// continues.
static DWORD MakeTramp48A890(void) {
  BYTE* t = static_cast<BYTE*>(
      VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (!t) return 0;
  memcpy(t, reinterpret_cast<void*>(0x0048A890),
         4);  // test byte ptr [eax+18h],1
  t[4] = 0x0F;
  t[5] = 0x84;  // je 0x48A8CB (rel32)
  *reinterpret_cast<DWORD*>(t + 6) =
      0x0048A8CB - (reinterpret_cast<DWORD>(t) + 10);
  t[10] = 0xE9;  // jmp 0x48A896
  *reinterpret_cast<DWORD*>(t + 11) =
      0x0048A896 - (reinterpret_cast<DWORD>(t) + 15);
  FlushInstructionCache(GetCurrentProcess(), t, 32);
  return reinterpret_cast<DWORD>(t);
}

static bool WriteJump(DWORD addr, int steal, DWORD target) {
  DWORD old;
  if (!VirtualProtect(reinterpret_cast<void*>(addr), steal,
                      PAGE_EXECUTE_READWRITE, &old))
    return false;
  BYTE* p = reinterpret_cast<BYTE*>(addr);
  p[0] = 0xE9;
  *reinterpret_cast<DWORD*>(p + 1) = target - (addr + 5);
  for (int i = 5; i < steal; i++) p[i] = 0x90;
  VirtualProtect(reinterpret_cast<void*>(addr), steal, old, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr),
                        steal);
  return true;
}

constexpr int kMaxThreads = 512;
static HANDLE g_suspended[kMaxThreads];
static int g_num_suspended;

static void ResumeAll(void) {
  for (int i = 0; i < g_num_suspended; i++) {
    ResumeThread(g_suspended[i]);
    CloseHandle(g_suspended[i]);
  }
  g_num_suspended = 0;
}

static bool InRange(DWORD eip, DWORD addr, int len) {
  return eip >= addr && eip < addr + static_cast<DWORD>(len);
}

static bool SuspendOthersSafely(void) {
  g_num_suspended = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  THREADENTRY32 te;
  te.dwSize = sizeof(te);
  DWORD pid = GetCurrentProcessId(), self = GetCurrentThreadId();
  bool ok = true;
  if (Thread32First(snap, &te)) {
    do {
      if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
      HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE,
                            te.th32ThreadID);
      if (!h) continue;
      if (SuspendThread(h) == static_cast<DWORD>(-1)) {
        CloseHandle(h);
        continue;
      }
      if (g_num_suspended >= kMaxThreads) {
        ResumeThread(h);
        CloseHandle(h);
        ok = false;
        break;
      }
      g_suspended[g_num_suspended++] = h;
      CONTEXT c;
      c.ContextFlags = CONTEXT_CONTROL;
      if (GetThreadContext(h, &c)) {
        if (InRange(c.Eip, kAddrDriver, kStealDriver) ||
            InRange(c.Eip, kAddrVisit, kStealVisit) ||
            InRange(c.Eip, kAddrSlerp, kStealSlerp)) {
          ok = false;
          break;
        }  // v1.4/v1.5
        if (g_key_ok)
          for (int k = 0; k < 3 && ok; k++)
            if (InRange(c.Eip, kKeySites[k], 5)) ok = false;
        if (g_ms_ok && InRange(c.Eip, kAddrMsinc, kStealMsinc)) ok = false;
        if (g_tf_ok &&
            (InRange(c.Eip, kAddrTf0, 5) || InRange(c.Eip, kAddrTf1, 5)))
          ok = false;
        if (g_loose_ok && InRange(c.Eip, kAddrLoose, 15)) ok = false;
        if (g_scenes_ok && InRange(c.Eip, kAddrScenes, 6)) ok = false;
        if (g_new_ok)
          for (int k = 0; k < 3 && ok; k++)
            if (InRange(c.Eip, kNewSites[k], 5)) ok = false;
        if (g_pres_ok && InRange(c.Eip, kAddrPresent, 5)) ok = false;
        if (g_col_ok && (InRange(c.Eip, kSiteCollideCall, 5) ||
                         InRange(c.Eip, kAddrPairStart, 7) ||
                         InRange(c.Eip, kAddrGenPass, 7)))
          ok = false;  // v1.13 / v1.14
        if (g_chg_ok)
          for (int k = 0; k < kNumChg && ok; k++)
            if (InRange(c.Eip, kChgHooks[k].addr, kChgHooks[k].steal))
              ok = false;
        if (!ok) break;
      }
    } while (Thread32Next(snap, &te));
  }
  CloseHandle(snap);
  if (!ok) ResumeAll();
  return ok;
}
