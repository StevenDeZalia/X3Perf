// X3Perf - src/math_speech.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Rotation maths: CPU detection, path choice, MathDispatch and the
// slerp hook; spoken announcements. Not a standalone file: it relies on the
// declarations of the files included before it.

// ===========================================================================
// v1.5: rotation math path + speech (the 1.4 lab code was here; see 1.4 folder)
// ===========================================================================
static const DWORD kAddrSlerp = 0x004F2240;
// sub esp,4Ch / fild [esp+50h] / push ebx / fld [0x564AF0] / fmul st(1),st
// clang-format off
static const BYTE  kSigSlerp[] = { 0x83,0xEC,0x4C, 0xDB,0x44,0x24,0x50, 0x53,
                                   0xD9,0x05,0xF0,0x4A,0x56,0x00, 0xDC,0xC9 };
// clang-format on
static const int kStealSlerp =
    7;  // sub esp,4Ch + fild [esp+50h] (stack-relative)

enum {
  kMathX87 = 0,
  kMathExact = 1,
  kMathSse2 = 2,
  kMathAvx = 3,
  kMathAuto = 4
};
static const char* kMathNames[] = {"x87", "Exact", "SSE2", "AVX", "Auto"};
static const char* kMathSpoken[] = {"x 87", "Exact", "S S E 2", "A V X",
                                    "Auto"};
static const char* kWalkSpoken[] = {"Original", "Compare", "Replacement",
                                    "Cached"};

static DWORD g_tramp_slerp;
static bool g_math_ok;               // slerp hooked
static int g_math_path = kMathAuto;  // requested path (may be kMathAuto)
static volatile LONG g_math_active =
    kMathX87;                   // path the hook uses (never kMathAuto)
static int g_math_compare = 1;  // requested compare setting
static volatile LONG g_math_compare_active;  // what the hook uses
static volatile LONG g_slerp_calls;          // calls since the last driver call
static ULONGLONG g_slerp_sum;
static DWORD g_slerp_frames;
static ULONGLONG g_mc_calls, g_mc_diff_values, g_mc_over1;
static LONG g_mc_max_diff;
static bool g_has_sse2, g_has_sse3, g_has_sse41, g_has_sse42, g_has_avx,
    g_has_fma, g_has_avx2, g_has_avx512_f, g_os_avx;
static bool g_hotkey3_down, g_hotkey4_down;
static int g_voice = 1;

// Reads CPUID / XGETBV once at start: SSE..AVX-512 flags and whether Windows
// saves AVX state. Every SIMD path and every prefetch is gated on these flags.
static void DetectCpu(void) {
  int r[4];
  __cpuid(r, 0);
  int max_leaf = r[0];
  __cpuid(r, 1);
  g_has_sse = ((r[3] >> 25) & 1) != 0;
  g_has_sse2 = ((r[3] >> 26) & 1) != 0;
  g_has_sse3 = (r[2] & 1) != 0;
  g_has_fma = ((r[2] >> 12) & 1) != 0;
  g_has_sse41 = ((r[2] >> 19) & 1) != 0;
  g_has_sse42 = ((r[2] >> 20) & 1) != 0;
  bool osxsave = ((r[2] >> 27) & 1) != 0;
  g_has_avx = ((r[2] >> 28) & 1) != 0;
  if (max_leaf >= 7) {
    __cpuidex(r, 7, 0);
    g_has_avx2 = ((r[1] >> 5) & 1) != 0;
    g_has_avx512_f = ((r[1] >> 16) & 1) != 0;
  }
  g_os_avx =
      osxsave && ((_xgetbv(0) & 6) == 6);  // Windows saves the AVX registers
}

static bool PathAvailable(int p) {
  switch (p) {
    case kMathX87:
    case kMathExact:
    case kMathAuto:
      return true;
    case kMathSse2:
      return g_has_sse2;
    case kMathAvx:
      return g_has_avx && g_has_avx2 && g_has_fma && g_os_avx;
  }
  return false;
}
static int ResolvePath(int p)  // Auto: AVX+FMA, else SSE2, else the game's x87
{
  if (p != kMathAuto) return PathAvailable(p) ? p : kMathX87;
  if (PathAvailable(kMathAvx)) return kMathAvx;
  if (PathAvailable(kMathSse2)) return kMathSse2;
  return kMathX87;
}

// Calls the game's own rotation interpolation (via the trampoline) with its
// register convention: EDI = A, ECX = B, ESI = result buffer, t on the stack
// (caller pops).
__declspec(noinline) static void CallOrigSlerp(const int* a, const int* b,
                                               int* result, int t) {
  // clang-format off
    __asm {
        push esi
        push edi
        push ebx
        mov  edi, a
        mov  ecx, b
        mov  esi, result
        push t
        call dword ptr [g_tramp_slerp]
        add  esp, 4
        pop  ebx
        pop  edi
        pop  esi
    }
  // clang-format on
}

// Runs one of our rotation-maths implementations (AVX+FMA, SSE2, or the
// bit-exact C port).
static inline void RunPath(int p, const int* a, const int* b, int t, int* out) {
  if (p == kMathAvx)
    Slerp1_AVXFMA(a, b, t, out);
  else if (p == kMathSse2)
    Slerp1_SSE2(a, b, t, out);
  else
    Slerp1_PortX87(a, b, t, out);  // kMathExact
}

static void __cdecl MathDispatch(const int* a, const int* b, int t, int* out) {
  int p = g_math_active;
  if (g_math_compare_active) {
    int fast[4];
    RunPath(p, a, b, t, fast);  // inputs fully read before anything is written
    CallOrigSlerp(a, b, out,
                  t);  // the game's own result is the one the game gets
    g_mc_calls++;
    for (int k = 0; k < 4; k++) {
      LONG d = fast[k] - out[k];
      if (d < 0) d = -d;
      if (d) {
        g_mc_diff_values++;
        if (d > 1) g_mc_over1++;
        if (d > g_mc_max_diff) g_mc_max_diff = d;
      }
    }
    return;
  }
  RunPath(p, a, b, t, out);
}

// Entry: [esp]=return, [esp+4]=t (caller pops), EDI=A, ECX=B, ESI=out.
// clang-format off
__declspec(naked) static void Hook_Slerp(void)
{
    __asm {
        add  dword ptr [g_slerp_calls], 1
        cmp  dword ptr [g_math_active], 0      ; kMathX87: the game's own function
        jne  ours
        jmp  dword ptr [g_tramp_slerp]
    ours:
        push esi                              ; out
        push dword ptr [esp + 8]              ; t
        push ecx                              ; B
        push edi                              ; A
        call MathDispatch
        add  esp, 16
        ret
    }
}
// clang-format on

// --- speech: a background thread owns the SAPI voice; Announce() never blocks
// ---
static HANDLE g_speech_event;
static CRITICAL_SECTION g_speech_cs;
constexpr int kSpeechChars = 512;  // v1.18.1: was 200 (see Announce)
static wchar_t g_speech_text[kSpeechChars];
static volatile LONG g_speech_state;  // 0 starting, 1 ready, -1 unavailable

static DWORD WINAPI SpeechThread(LPVOID) {
  if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) {
    g_speech_state = -1;
    return 0;
  }
  ISpVoice* v = NULL;
  if (FAILED(CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_ALL, IID_ISpVoice,
                              (void**)&v)) ||
      !v) {
    g_speech_state = -1;
    CoUninitialize();
    return 0;
  }
  g_speech_state = 1;
  for (;;) {
    WaitForSingleObject(g_speech_event, INFINITE);
    wchar_t txt[kSpeechChars];
    EnterCriticalSection(&g_speech_cs);
    wcsncpy_s(txt, kSpeechChars, g_speech_text,
              _TRUNCATE);  // v1.18.1: never fails
    LeaveCriticalSection(&g_speech_cs);
    v->Speak(txt, SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML,
             NULL);  // newest replaces older
  }
}

static DWORD WINAPI
BeepThread(LPVOID p)  // fallback when speech is off or unavailable
{
  int kind = static_cast<int>(
      reinterpret_cast<INT_PTR>(p));  // 0..2 walk modes, 10 = math change
  if (kind == kModeReplacement)
    Beep(1200, 180);
  else if (kind == kModeOriginal)
    Beep(500, 180);
  else if (kind == kModeCompare) {
    Beep(800, 120);
    Sleep(60);
    Beep(800, 120);
  } else {
    Beep(900, 70);
    Sleep(40);
    Beep(900, 70);
    Sleep(40);
    Beep(900, 70);
  }
  return 0;
}

// Speaks a short status line on the speech thread (never blocks the game), or
// beeps if speech is off or unavailable. The text is cut to fit the speech
// buffer (see the 1.18.1 crash).
static void Announce(const char* text, int beep_kind) {
  if (g_voice && g_speech_event && g_speech_state >= 0) {
    EnterCriticalSection(&g_speech_cs);
    // v1.18.1 fix: 1.18.1's first build crashed at injection (c0000409, invalid
    // parameter): its longer "ready" line (over 200 characters) did not fit,
    // MultiByteToWideChar wrote no ending zero, and wcscpy_s in the speech
    // thread stopped the process. Now the text is cut to fit first and the
    // buffer always ends in a zero.
    char cut[kSpeechChars];
    _snprintf_s(cut, sizeof(cut), _TRUNCATE, "%s", text);
    if (!MultiByteToWideChar(CP_ACP, 0, cut, -1, g_speech_text, kSpeechChars))
      g_speech_text[0] = 0;
    g_speech_text[kSpeechChars - 1] = 0;
    LeaveCriticalSection(&g_speech_cs);
    SetEvent(g_speech_event);
  } else {
    HANDLE h = CreateThread(
        NULL, 0, BeepThread,
        reinterpret_cast<LPVOID>(static_cast<INT_PTR>(beep_kind)), 0, NULL);
    if (h) CloseHandle(h);
  }
}

// Builds the spoken description of the current rotation-maths path ("Math:
// Auto, A V X").
static void MathSpoken(char* buf, size_t n) {
  if (g_math_path == kMathAuto)
    _snprintf_s(buf, n, _TRUNCATE, "Math: Auto, %s",
                kMathSpoken[g_math_active]);
  else
    _snprintf_s(buf, n, _TRUNCATE, "Math: %s", kMathSpoken[g_math_path]);
}

typedef void(__cdecl* DriverFn)(void);
