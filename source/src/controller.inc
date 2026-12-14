// X3Perf - src/controller.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Controller check: the XInputGetState wrapper, its log and its
// signature checks. Not a standalone file: it relies on the declarations of the
// files included before it.

// ---- v1.18.1: controller check (XInputGetState)
// ---------------------------------------------- 1.18's profile: the game calls
// XInputGetState (XINPUT1_3 ordinal 2, through the thunk at 0x4FB456 = jmp
// [0x532304]) from three places; with no controller connected each call makes
// XInput scan the registry and devices (RegOpenKeyEx, DeviceIoControl,
// SetupAPI), ~0.15-0.2 ms per frame in calm, and the same scan is what the game
// spun on while it was in the background. The IAT slot is pointed at
// Hook_XInputGetState, which always counts and times the real call
// (X3Perf-input.log).
//   XInputMode 0 OFF    : every call goes to XInput (measured only)
//   XInputMode 1 SHADOW : every call goes to XInput; counts the calls the cache
//   WOULD have answered
//                         and how often XInput said "connected" when the cache
//                         would have said "not connected" (= how late a newly
//                         plugged-in controller would be seen)
//   XInputMode 2 ON     : after XInput reports ERROR_DEVICE_NOT_CONNECTED for a
//   slot, that slot
//                         answers ERROR_DEVICE_NOT_CONNECTED by itself (state
//                         untouched) until XInputRetryMs has passed, then asks
//                         XInput again. A connected controller is never cached:
//                         every call for it goes to XInput.
// Also counted: failed calls that wrote to the caller's state buffer (the cache
// never writes; the game zeroes the buffer before two of the three calls and
// ignores it on failure in the third).
static const DWORD kIatXInputGetState = 0x00532304;
static const DWORD kAddrXInputThunk = 0x004FB456;
static const BYTE kSigXInputThunk[] = {0xFF, 0x25, 0x04, 0x23, 0x53, 0x00};
static const DWORD kXInputCalls[3] = {0x004CE458, 0x004D420B,
                                      0x004D5DE4};  // call 0x4FB456
static const char* kXInputModeNames[3] = {"OFF", "SHADOW", "ON"};
typedef DWORD(WINAPI* XInputGetState_t)(DWORD, void*);
static XInputGetState_t g_xin_real;
static bool g_xin_ok;
static int g_xin_mode = 2, g_xin_retry_ms = 1000;
static FILE* g_xin_log;
static ULONGLONG
    g_xin_last_ask[4];  // tick of the last real call that said "not connected"
static bool
    g_xin_absent[4];    // last real answer for the slot was "not connected"
static DWORD g_xc[16];  // per-second counters (indices below)
enum {
  kXcCalls,
  kXcReal,
  kXcCached,
  kXcOk,
  kXcNc,
  kXcOther,
  kXcWould,
  kXcLate,
  kXcWrote,
  kXcS0,
  kXcS1,
  kXcS2,
  kXcSx,
  kXcBadidx,
  kXcN
};
static unsigned __int64 g_xc_ticks, g_xc_max;
static unsigned __int64 g_xt[kXcN], g_xt_ticks;  // session totals
static ULONGLONG g_xc_last;

static void XinFlush(ULONGLONG now) {
  if (g_xin_log) {
    double ms =
        g_tsc_per_ms > 0 ? static_cast<double>(g_xc_ticks) / g_tsc_per_ms : 0;
    double mx = g_tsc_per_ms > 0
                    ? static_cast<double>(g_xc_max) * 1000.0 / g_tsc_per_ms
                    : 0;
    fprintf(g_xin_log,
            "%.1f,%s,%lu,%lu,%lu,%lu,%lu,%lu,%.3f,%.1f,%lu,%lu,%lu,%lu,%lu,%lu,"
            "%lu,%lu\n",
            (now - g_start_tick) / 1000.0, kXInputModeNames[g_xin_mode],
            g_xc[kXcCalls], g_xc[kXcReal], g_xc[kXcCached], g_xc[kXcOk],
            g_xc[kXcNc], g_xc[kXcOther], ms, mx, g_xc[kXcWould], g_xc[kXcLate],
            g_xc[kXcWrote], g_xc[kXcS0], g_xc[kXcS1], g_xc[kXcS2], g_xc[kXcSx],
            g_xc[kXcBadidx]);
    fflush(g_xin_log);
  }
  for (int i = 0; i < kXcN; i++) {
    g_xt[i] += g_xc[i];
    g_xc[i] = 0;
  }
  g_xt_ticks += g_xc_ticks;
  g_xc_ticks = 0;
  g_xc_max = 0;
  g_xc_last = now;
}

static DWORD WINAPI Hook_XInputGetState(DWORD idx, void* state) {
  DWORD site = reinterpret_cast<DWORD>(_ReturnAddress());
  ULONGLONG now = GetTickCount64();
  g_xc[kXcCalls]++;
  g_xc[site == kXInputCalls[0] + 5   ? kXcS0
       : site == kXInputCalls[1] + 5 ? kXcS1
       : site == kXInputCalls[2] + 5 ? kXcS2
                                     : kXcSx]++;
  bool cache_would_answer = false;
  if (idx < 4)
    cache_would_answer =
        g_xin_absent[idx] &&
        now - g_xin_last_ask[idx] < static_cast<ULONGLONG>(g_xin_retry_ms);
  else
    g_xc[kXcBadidx]++;
  DWORD r;
  if (cache_would_answer && g_xin_mode == 2) {
    g_xc[kXcCached]++;
    g_xc[kXcNc]++;
    r = ERROR_DEVICE_NOT_CONNECTED;
  } else {
    BYTE before[16];
    bool have = false;
    if (state) __try {
        memcpy(before, state, 16);
        have = true;
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
    unsigned __int64 t0 = __rdtsc();
    r = g_xin_real(idx, state);
    unsigned __int64 dt = __rdtsc() - t0;
    g_xc[kXcReal]++;
    g_xc_ticks += dt;
    if (dt > g_xc_max) g_xc_max = dt;
    if (r == ERROR_SUCCESS)
      g_xc[kXcOk]++;
    else if (r == ERROR_DEVICE_NOT_CONNECTED)
      g_xc[kXcNc]++;
    else
      g_xc[kXcOther]++;
    if (r != ERROR_SUCCESS && have) __try {
        if (memcmp(before, state, 16)) g_xc[kXcWrote]++;
      } __except (EXCEPTION_EXECUTE_HANDLER) {
      }
    if (cache_would_answer) {
      g_xc[kXcWould]++;  // SHADOW / OFF: the cache would have answered this one
      if (r != ERROR_DEVICE_NOT_CONNECTED)
        g_xc[kXcLate]++;  // ... and would have been wrong
    } else if (idx < 4) {
      // a call the cache would also have made: it sets the cache's state
      g_xin_absent[idx] = r == ERROR_DEVICE_NOT_CONNECTED;
      g_xin_last_ask[idx] = now;
    }
  }
  if (now - g_xc_last >= 1000) XinFlush(now);
  return r;
}

static bool XinCheck(void) {
  if (!BytesMatch(kAddrXInputThunk, kSigXInputThunk, sizeof(kSigXInputThunk))) {
    Log(g_log, "# controller check: bytes at 0x4FB456 differ - not hooked\n");
    return false;
  }
  for (int k = 0; k < 3; k++) {
    BYTE sig[5];
    sig[0] = 0xE8;
    *reinterpret_cast<DWORD*>(sig + 1) =
        kAddrXInputThunk - (kXInputCalls[k] + 5);
    if (!BytesMatch(kXInputCalls[k], sig, 5)) {
      Log(g_log, "# controller check: call at %08lX differs - not hooked\n",
          kXInputCalls[k]);
      return false;
    }
  }
  HMODULE xi = GetModuleHandleA("XINPUT1_3.dll"), owner = NULL;
  DWORD cur = *reinterpret_cast<DWORD*>(kIatXInputGetState);
  FARPROC want = xi ? GetProcAddress(xi, reinterpret_cast<LPCSTR>(2)) : NULL;
  GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     reinterpret_cast<LPCSTR>(cur), &owner);
  if (!xi || owner != xi || reinterpret_cast<DWORD>(want) != cur) {
    Log(g_log,
        "# controller check: import slot 0x532304 = %08lX (XINPUT1_3 %p, "
        "ordinal 2 %p) - not hooked\n",
        cur, xi, want);
    return false;
  }
  g_xin_real = reinterpret_cast<XInputGetState_t>(cur);
  return true;
}
static bool XinPatch(void) {
  DWORD old;
  if (!VirtualProtect(reinterpret_cast<void*>(kIatXInputGetState), 4,
                      PAGE_READWRITE, &old))
    return false;
  InterlockedExchange(
      reinterpret_cast<volatile LONG*>(kIatXInputGetState),
      static_cast<LONG>(reinterpret_cast<DWORD>(&Hook_XInputGetState)));
  VirtualProtect(reinterpret_cast<void*>(kIatXInputGetState), 4, old, &old);
  return true;
}
