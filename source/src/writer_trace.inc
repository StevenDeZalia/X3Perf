// X3Perf - src/writer_trace.inc (part of X3Perf.cpp; included once, in order,
// by X3Perf.cpp). Writer trace (development): CPU data breakpoints that record
// which game instruction writes watched links. Not a standalone file: it relies
// on the declarations of the files included before it.

// ===========================================================================
// v1.7.2: writer trace with CPU data breakpoints (debug registers), game thread
// only.
// ===========================================================================
static int g_writer_trace = 1;  // ini WriterTrace
static DWORD g_main_tid;        // game thread (set on the first driver call)
static HANDLE g_main_thread, g_dbg_event, g_dbg_done;
static volatile DWORD
    g_dbg_addr[4];  // addresses to watch (4 bytes each), 0 = unused
static volatile LONG g_dbg_armed, g_dbg_arms;  // currently armed / times armed
static ULONGLONG g_dbg_armed_at;
static PVOID g_veh;
struct WriteHit {
  DWORD eip, esp0, esp1, esp2, ebp_ret, which, frame, in_walk;
};
constexpr int kMaxHits = 256;
static WriteHit g_hits[kMaxHits];
static volatile LONG g_hit_count, g_hit_logged;
static volatile LONG g_hit_total;

// Vectored exception handler for the writer trace: on a data-breakpoint hit
// (single step, game thread, armed) records the writing instruction and a few
// return addresses.
static LONG CALLBACK WriterVeh(PEXCEPTION_POINTERS ep) {
  if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP)
    return EXCEPTION_CONTINUE_SEARCH;
  if (GetCurrentThreadId() != g_main_tid) return EXCEPTION_CONTINUE_SEARCH;
  CONTEXT* c = ep->ContextRecord;
  DWORD which = c->Dr6 & 0xF;
  if (!which || !g_dbg_armed) return EXCEPTION_CONTINUE_SEARCH;
  InterlockedIncrement(&g_hit_total);
  LONG k = g_hit_count;
  if (k < kMaxHits) {
    WriteHit& h = g_hits[k];
    h.eip = reinterpret_cast<DWORD>(
        ep->ExceptionRecord->ExceptionAddress);  // instruction after the write
    h.which = which;
    h.frame = g_frame_no;
    h.in_walk = static_cast<DWORD>(g_in_walk);
    h.esp0 = h.esp1 = h.esp2 = h.ebp_ret = 0;
    __try {
      const DWORD* sp = reinterpret_cast<const DWORD*>(c->Esp);
      h.esp0 = sp[0];
      h.esp1 = sp[1];
      h.esp2 = sp[2];
      if (c->Ebp) h.ebp_ret = (reinterpret_cast<const DWORD*>(c->Ebp))[1];
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_hit_count = k + 1;
  }
  c->Dr6 = 0;
  return EXCEPTION_CONTINUE_EXECUTION;
}

// Helper thread: sets / clears the game thread's debug registers (a thread
// cannot safely change its own debug registers with SetThreadContext).
static DWORD WINAPI DbgThread(LPVOID) {
  for (;;) {
    WaitForSingleObject(g_dbg_event, INFINITE);
    if (!g_main_thread) continue;
    if (SuspendThread(g_main_thread) == static_cast<DWORD>(-1)) continue;
    CONTEXT c;
    memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (GetThreadContext(g_main_thread, &c)) {
      c.Dr0 = g_dbg_addr[0];
      c.Dr1 = g_dbg_addr[1];
      c.Dr2 = g_dbg_addr[2];
      c.Dr3 = g_dbg_addr[3];
      DWORD dr7 = 0;
      for (int i = 0; i < 4; i++)
        if (g_dbg_addr[i])
          dr7 |= (1u << (i * 2)) | (1u << (16 + i * 4)) |
                 (3u << (18 + i * 4));  // local enable, write, 4 bytes
      c.Dr7 = dr7;
      c.Dr6 = 0;
      SetThreadContext(g_main_thread, &c);
    }
    ResumeThread(g_main_thread);
  }
}

static void ArmWatch(DWORD a0, DWORD a1, DWORD a2, DWORD a3)  // all 0 = disarm
{
  if (!g_dbg_event) return;
  g_dbg_addr[0] = a0;
  g_dbg_addr[1] = a1;
  g_dbg_addr[2] = a2;
  g_dbg_addr[3] = a3;
  g_dbg_armed = (a0 | a1 | a2 | a3) ? 1 : 0;
  SetEvent(g_dbg_event);
}

// The sibling subtrees that swapped: walk up from A and B (parent pointers,
// verified in 1.7.1) to their first common ancestor; the two nodes just below
// it are the siblings.
static void WatchSwap(DWORD a, DWORD b) {
  if (!g_writer_trace || g_dbg_armed || g_dbg_arms >= 10 || !a || !b) return;
  DWORD ca[64], cb[64];
  int na = 0, nb = 0;
  for (DWORD x = a; x && na < 64; x = GameDword(x + 0x18)) ca[na++] = x;
  for (DWORD x = b; x && nb < 64; x = GameDword(x + 0x18)) cb[nb++] = x;
  int i = na - 1, j = nb - 1;  // compare from the roots down
  while (i >= 0 && j >= 0 && ca[i] == cb[j]) {
    i--;
    j--;
  }
  if (i < 0 || j < 0) return;  // one is an ancestor of the other
  DWORD sa = ca[i], sb = cb[j];
  ArmWatch(sa, sa + 4, sb, sb + 4);  // next and prev links of both
  g_dbg_arms++;
  g_dbg_armed_at = GetTickCount64();
  Log(g_cache_log,
      "WATCH armed (#%ld) frame %lu: sibling subtrees %08lX (from %08lX) and "
      "%08lX (from %08lX), common parent %08lX; watching next/prev of both\n",
      g_dbg_arms, g_frame_no, sa, a, sb, b, (i + 1 < na) ? ca[i + 1] : 0);
}

static void FlushHits(ULONGLONG now)  // main thread, outside the handler
{
  LONG n = g_hit_count;
  while (g_hit_logged < n) {
    const WriteHit& h = g_hits[g_hit_logged++];
    Log(g_cache_log,
        "WRITE-HIT frame %lu: after-eip %08lX watch %lu in-walk %lu  stack "
        "%08lX %08lX %08lX  [ebp+4] %08lX\n",
        h.frame, h.eip, h.which, h.in_walk, h.esp0, h.esp1, h.esp2, h.ebp_ret);
  }
  if (g_dbg_armed &&
      (now - g_dbg_armed_at > 120000 ||
       g_hit_total > 200)) {  // keep each watch 2 min or 200 hits
    ArmWatch(0, 0, 0, 0);
    Log(g_cache_log, "WATCH disarmed (total hits so far %ld)\n", g_hit_total);
  }
}

// v1.7: what a CACHED build would have done this frame, and whether it would
// have been right.
static void FollowStartSamples(void)  // v1.7.3: right after the walk
{
  for (int k = 0; k < g_ss_n && g_ss_logged < 60; k++, g_ss_logged++) {
    const StartSampleRec& s = g_ss[k];
    bool active = false;
    for (size_t j = 0; j < g_actual.size(); j++)
      if (g_actual[j] == s.node) {
        active = true;
        break;
      }
    Log(g_cache_log,
        "START-NOT-CACHED frame %lu %s node %08lX caller %08lX: in last tree "
        "%s; after next walk: did work %s, link %08lX flags %08lX parent %08lX "
        "owner %08lX\n",
        s.frame, kChgHooks[s.hook].name, s.node, s.caller,
        s.in_tree ? "yes" : "no", active ? "yes" : "no",
        GameDword(s.node + 0x258), GameDword(s.node + 0x1F4),
        GameDword(s.node + 0x18), GameDword(s.node + 0x1C));
  }
  g_ss_n = 0;
}
