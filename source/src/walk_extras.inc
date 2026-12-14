// X3Perf - src/walk_extras.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Millisecond event loop shortcut (Hook_MsInc), transform pass
// timing (Hook_Tf0 / Tf1), key-data prefetch, call-site helpers. Not a
// standalone file: it relies on the declarations of the files included before
// it.

// v1.9.4: millisecond event loop increment (see header)
static const DWORD kAddrMsinc = 0x0048FD45;
static const int kStealMsinc = 13;
static const BYTE kSigMsinc[13] = {0x83, 0xC3, 0x01, 0x3B, 0x5C, 0x24, 0x10,
                                   0x0F, 0x8C, 0x0E, 0xFF, 0xFF, 0xFF};
static DWORD g_ms_loop_top = 0x0048FC60, g_ms_loop_exit = 0x0048FD52;
static bool g_ms_ok;
static int g_ms_fast = 1;
static DWORD g_ms_steps,
    g_ms_skipped;  // per window: increments taken, milliseconds skipped
static ULONGLONG g_tot_ms_steps, g_tot_ms_skipped;

// v1.9.5: timestamps around the transform pass (see header)
static const DWORD kAddrTf0 = 0x004729B9, kAddrTf1 = 0x004729EC;
static const BYTE kSigTf0[5] = {0xA1, 0x4C, 0x46, 0x60,
                                0x00};  // mov eax,[0x60464C]
static const BYTE kSigTf1[5] = {0x8B, 0x50, 0x18, 0x39,
                                0x1A};  // mov edx,[eax+18h] / cmp [edx],ebx
static DWORD g_tf_back0 = 0x004729BE, g_tf_back1 = 0x004729F1;
static bool g_tf_ok;
static DWORD g_tf_t0_lo, g_tf_t0_hi, g_tf_sum_lo, g_tf_sum_hi, g_tf_calls;
// HOOK CONTRACT  0x4729B9 (start of the transform pass), entered by a 5-byte
// jmp.
//   Saves the TSC in g_tf_t0; preserves EAX / EDX; re-executes the displaced
//   "mov eax,[0x60464C]" and jumps back to 0x4729BE. Signature: kSigTf0.
// clang-format off
__declspec(naked) static void Hook_Tf0(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        mov  g_tf_t0_lo, eax
        mov  g_tf_t0_hi, edx
        pop  eax
        pop  edx
        mov  eax, dword ptr ds:[0x0060464C]   // displaced instruction
        jmp  dword ptr [g_tf_back0]
    }
}
// clang-format on
// HOOK CONTRACT  0x4729EC (end of the transform pass), entered by a 5-byte jmp.
//   Adds the elapsed TSC to g_tf_sum; preserves EAX / EDX; re-executes "mov
//   edx,[eax+18h] / cmp [edx],ebx" and jumps to 0x4729F1 with the flags of that
//   cmp intact. Signature: kSigTf1.
// clang-format off
__declspec(naked) static void Hook_Tf1(void)
{
    __asm {
        push edx
        push eax
        rdtsc
        sub  eax, g_tf_t0_lo
        sbb  edx, g_tf_t0_hi
        add  g_tf_sum_lo, eax
        adc  g_tf_sum_hi, edx
        inc  g_tf_calls
        pop  eax
        pop  edx
        mov  edx, [eax + 0x18]                 // displaced instructions
        cmp  [edx], ebx
        jmp  dword ptr [g_tf_back1]             // flags of the cmp go to the je at 0x4729F1
    }
}
// clang-format on
// HOOK CONTRACT  0x48FD45 (13-byte increment of the per-millisecond event
// loop), entered by a jmp.
//   In: EBX = current millisecond i, [esp+10h] = loop end (the game's own frame
//   layout). Fast: steps EBX straight to the next j with j % 33 == 1 (the only
//   ms where the game acts) and jumps to the loop top 0x48FC60, or to the exit
//   0x48FD52 at the end. Original: i + 1, same exits. Uses EAX / EDX (dead at
//   this point in the game's code); ECX preserved. Signature: kSigMsinc.
// clang-format off
__declspec(naked) static void Hook_MsInc(void)
{
    __asm {
        cmp  g_ms_fast, 0
        je   orig
        lea  eax, [ebx + 1]                 // j = i + 1
        cmp  eax, 1
        jg   calc
        mov  eax, 1                         // no i <= 0 has i % 33 == 1: next is 1
        jmp  have
    calc:
        push ecx
        push eax
        dec  eax                            // j - 1 > 0
        xor  edx, edx
        mov  ecx, 33
        div  ecx                            // edx = (j - 1) % 33
        pop  eax
        pop  ecx
        test edx, edx
        jz   have
        add  eax, 33
        sub  eax, edx                       // next j with j % 33 == 1
    have:
        mov  edx, eax
        sub  edx, ebx
        dec  edx
        add  g_ms_skipped, edx
        inc  g_ms_steps
        cmp  eax, [esp + 0x10]              // the loop's end, read as the game reads it
        jge  done
        mov  ebx, eax
        jmp  dword ptr [g_ms_loop_top]
    done:
        jmp  dword ptr [g_ms_loop_exit]       // 0x48FD52 reloads EBX and EDI
    orig:
        inc  g_ms_steps
        add  ebx, 1
        cmp  ebx, [esp + 0x10]
        jl   top
        jmp  dword ptr [g_ms_loop_exit]
    top:
        jmp  dword ptr [g_ms_loop_top]
    }
}
// clang-format on
// Prefetches the key data a node's pose code will read next, using last frame's
// addresses from its hint slot: the path record, keys i and i+1 of channels
// 0-2, and the 6 last keys.
static inline void PrefetchKeys(const KeyHint* h) {
  if (!h->rec) return;
  const char* r = reinterpret_cast<const char*>(h->rec);
  _mm_prefetch(r, _MM_HINT_T0);
  _mm_prefetch(r + 0x57, _MM_HINT_T0);  // record may span 2 lines
  for (int ch = 0; ch < 3; ch++) {
    if (!h->arr[ch]) continue;
    const char* k = reinterpret_cast<const char*>(h->arr[ch]) +
                    h->idx[ch] * 0x50;  // keys i and i+1: 160 bytes
    _mm_prefetch(k, _MM_HINT_T0);
    _mm_prefetch(k + 0x40, _MM_HINT_T0);
    _mm_prefetch(k + 0x80, _MM_HINT_T0);
    _mm_prefetch(k + 0x9F, _MM_HINT_T0);
  }
  for (int j = 0; j < 6; j++)
    if (h->last[j]) _mm_prefetch(h->last[j], _MM_HINT_T0);
}
static bool BytesMatch(DWORD addr, const BYTE* sig, size_t n);
// True if the call site still holds "call 0x497390" (E8 + rel32): signature
// check for KeyStub.
static bool KeySiteMatches(DWORD site) {
  BYTE sig[5];
  sig[0] = 0xE8;
  *reinterpret_cast<DWORD*>(sig + 1) = kAddrKeysearch - (site + 5);
  return BytesMatch(site, sig, 5);
}
// Points an existing 5-byte call instruction at a new target (the E8 opcode is
// kept).
static bool WriteCall(DWORD site, DWORD target) {
  DWORD old;
  if (!VirtualProtect(reinterpret_cast<void*>(site), 5, PAGE_EXECUTE_READWRITE,
                      &old))
    return false;
  BYTE* p = reinterpret_cast<BYTE*>(site);
  *reinterpret_cast<DWORD*>(p + 1) =
      target - (site + 5);  // the call opcode stays
  VirtualProtect(reinterpret_cast<void*>(site), 5, old, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), 5);
  return true;
}
