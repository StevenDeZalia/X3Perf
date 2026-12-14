// X3Perf - src/key_hints.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Keyframe search hints: KeySearchC replaces the game's binary key
// search at the three ScenePose call sites. Not a standalone file: it relies on
// the declarations of the files included before it.

// v1.7.5: one root of a cached frame. Returns false if this root must be walked
// in full.
// ---------------------------------------------------------------------------
// v1.9: keyframe search hints
// ---------------------------------------------------------------------------
static const DWORD kAddrKeysearch = 0x00497390;
static const DWORD kKeySites[3] = {0x0048E5D4, 0x0048E798,
                                   0x0048E9A0};  // call 0x497390
static const BYTE kSigKeysearch[] = {0x83, 0xC1, 0xFF, 0x53, 0x8B, 0x5C,
                                     0x24, 0x08, 0x8D, 0x04, 0x89, 0x56,
                                     0xC1, 0xE0, 0x04, 0x33, 0xF6};
static KeyHint*
    g_hint_cur;        // slot of the node being worked on (cached frames only)
static bool g_key_ok;  // call sites redirected
static int g_key_fast = 1;  // v1.9.1: 1 = Fast (slots, hint and/or prefetch), 0
                            // = game's search only
static int g_key_hint = 1;  // use the hint index (when Fast)
static int g_key_prefetch = 1;  // v1.9.1: prefetch key data ahead (when Fast)
static int g_key_compare;  // 1 = run both, count differences, return the game's
static DWORD g_ks_calls, g_ks_no_slot, g_ks_hit_same, g_ks_hit_next, g_ks_miss,
    g_ks_cmp, g_ks_cmp_bad;  // per window
static ULONGLONG g_tot_ks_calls, g_tot_ks_hit, g_tot_ks_miss, g_tot_ks_cmp,
    g_tot_ks_cmp_bad;
static int g_ks_details;

// The game's own search, called exactly as the game calls it (ECX = count, EDI
// = time, array on stack).
// clang-format off
__declspec(naked) static int __cdecl OrigKeySearch(int /*n*/, const int* /*keys*/, int /*t*/)
{
    __asm {
        push edi
        mov  ecx, [esp + 8]
        mov  eax, [esp + 12]
        mov  edi, [esp + 16]
        push eax
        mov  eax, kAddrKeysearch
        call eax
        add  esp, 4
        pop  edi
        ret
    }
}
// clang-format on
static __forceinline int KeyTime(const int* a, int i) {
  return a[i * 20];
}  // key i's time (keys are 0x50 bytes)
// Accept index i only if it is the answer by definition (see header). Under
// non-decreasing key times this is the index the binary search returns.
static inline bool KeyFits(const int* a, int n, int i, int t) {
  if (i < 0 || i > n - 1) return false;
  if (i == n - 1) return t >= KeyTime(a, i);
  return KeyTime(a, i) < t && t < KeyTime(a, i + 1);
}
// v1.9.1: record the path record and the last-key addresses FUN_0048D760 reads
static void SlotRecord(KeyHint* h, const int* rec) {
  h->rec = rec;
  h->last[0] =
      rec[0] ? reinterpret_cast<const char*>(rec[1]) + rec[0] * 0x50 - 0x50 : 0;
  h->last[1] =
      rec[2] ? reinterpret_cast<const char*>(rec[3]) + rec[2] * 0x50 - 0x50 : 0;
  h->last[2] =
      rec[4] ? reinterpret_cast<const char*>(rec[5]) + rec[4] * 0x50 - 0x50 : 0;
  h->last[3] =
      rec[6] ? reinterpret_cast<const char*>(rec[7]) + rec[6] * 0x0C - 0x0C : 0;
  h->last[4] =
      rec[8] ? reinterpret_cast<const char*>(rec[9]) + rec[8] * 0x14 - 0x14 : 0;
  h->last[5] =
      rec[10] ? reinterpret_cast<const char*>(rec[11]) + rec[10] * 0x0C - 0x0C
              : 0;
}
// Replacement for the game's binary key search (0x497390) at the three
// ScenePose call sites. Tries last frame's index i, then i+1, accepting one
// only if KeyFits proves it is the answer; otherwise runs the game's search. In
// KeyCompare mode both run and the game's answer wins. n = key count, a = key
// array, t = time, ch = channel 0-2, rec = ScenePose path record.
static int __cdecl KeySearchC(int n, const int* a, int t, int ch,
                              const int* rec) {
  g_ks_calls++;
  KeyHint* h = g_hint_cur;
  if (!h || !g_key_fast) {
    g_ks_no_slot++;
    return OrigKeySearch(n, a, t);
  }
  if (h->rec != rec) SlotRecord(h, rec);
  int r = -1;
  if (g_key_hint && h->arr[ch] == a) {
    int i = h->idx[ch];
    if (KeyFits(a, n, i, t)) {
      r = i;
      g_ks_hit_same++;
    } else if (KeyFits(a, n, i + 1, t)) {
      r = i + 1;
      g_ks_hit_next++;
    }
  }
  if (r < 0) {
    g_ks_miss++;
    r = OrigKeySearch(n, a, t);
  } else if (g_key_compare) {
    int o = OrigKeySearch(n, a, t);
    g_ks_cmp++;
    if (o != r) {
      g_ks_cmp_bad++;
      if (g_ks_details < 100) {
        g_ks_details++;
        Log(g_cache_log,
            "KEY-MISMATCH frame %lu channel %d keys %08lX n %d t %d: hint %d, "
            "game %d\n",
            g_frame_no, ch, reinterpret_cast<DWORD>(a), n, t, r, o);
      }
      r = o;  // the game's answer wins
    }
  }
  h->arr[ch] = a;
  h->idx[ch] = r;
  return r;
}
// At all three call sites EAX holds ScenePose's path record (v1.9.1: passed on
// as 'rec').
// clang-format off
#define KEY_STUB(CH) __declspec(naked) static void KeyStub##CH(void) { __asm { \
    __asm mov edx, [esp + 4] \
    __asm push eax \
    __asm push CH \
    __asm push edi \
    __asm push edx \
    __asm push ecx \
    __asm call KeySearchC \
    __asm add esp, 20 \
    __asm ret } }
// clang-format on
KEY_STUB(0)
KEY_STUB(1)
KEY_STUB(2)
static void* const kKeyStubs[3] = {reinterpret_cast<void*>(&KeyStub0),
                                   reinterpret_cast<void*>(&KeyStub1),
                                   reinterpret_cast<void*>(&KeyStub2)};
