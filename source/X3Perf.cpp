#if !defined(_M_IX86)
#error X3Perf must be built as 32-bit x86 (use the "x86 Native Tools Command Prompt").
#endif
#define WIN32_LEAN_AND_MEAN
// clang-format off
// ===========================================================================================
// X3Perf.dll - performance patches for X3: Terran Conflict 3.4 (Steam), loaded into the running
// game by X3PerfInject.exe. Nothing on disk is changed.
//
// HOW TO READ THIS CODE
//   Every feature follows the same pattern:
//     1. A signature check: the exact bytes at the game address must match (BytesMatch), or the
//        feature is not installed. All addresses are for X3TC.exe 3.4 at base 0x00400000.
//     2. A redirect: a call target, a jump or an import slot is pointed at our code.
//     3. A fast path with a switch back to the game's own code (hotkey and X3Perf.ini), plus
//        Shadow / Compare / Check modes that run both and count disagreements.
//     4. A safety net at runtime (periodic checked walks, shadow passes, SEH around every read of
//        game memory). Any failure returns the feature to the game's code for the session.
//   All patched code runs on the game's main thread. Extra threads: install, speech, beep,
//   profiler sampler (Profile=1) and the writer-trace helper (WriterTrace=1).
//
// FILE MAP (src\, included in this order at the end of this file; each relies on the ones before)
//   state.inc ............ game addresses, signatures, walk modes, shared state, Log()
//   walk.inc ............. calling into the game, relevant set, pending check, iterative walker
//   key_hints.inc ........ keyframe search hints (KeySearchC, KeyStub0-2)
//   walk_extras.inc ...... millisecond loop, transform timing, key prefetch, call-site helpers
//   cached_walk.inc ...... CachedRoot, TopLevelVisit / Hook_Visit, idle-root skip (loose, scenes)
//   patch_shadow.inc ..... patch shadow (PatchShadow=1, measurement only): predicted cache updates, root lists
//   math_speech.inc ...... CPU detection, rotation maths (Hook_Slerp), speech (Announce)
//   change_hooks.inc ..... change hooks (kChgHooks, ChgCheck), pending set, new nodes, list sort
//   writer_trace.inc ..... data-breakpoint writer trace (development)
//   profiler.inc ......... sampling profiler (Profile=1)
//   census.inc ........... SimulateCached, CensusCheck, DumpHooks
//   frame_timing.inc ..... live node count, frame-timing state, CPU time
//   collision.inc ........ collision copy, trusted-order skipping, prediction, order / shadow checks
//   shots.inc ............ shot counter (list 0)
//   collide_hook.inc ..... Hook_Collide (per-frame entry to the collision pass)
//   d3dx_exports.inc ..... D3DX counters, collide log, export map, module list
//   d3dx_profile.inc ..... D3DX effect / preshader profile (D3DXProfile=1, measurement only)
//   d3dx_preskip.inc ..... D3DX preshader skip (D3DXPreSkip) and preshader shadow (D3DXPreShadow)
//   d3dx_cache.inc ....... D3DX lookup cache (D3DXCache): per-draw name / used lookups
//   frame_window.inc ..... Present timing, core classes, once-a-second log row (FlushWindow)
//   ui.inc ............... window title, walk / maths mode switches
//   controller.inc ....... controller check (Hook_XInputGetState)
//   sysinfo.inc .......... system summary at the top of X3Perf.log (SystemInfo), power changes
//   driver.inc ........... hotkeys (PollHotkey), per-frame driver hook (Hook_Driver)
//   patching.inc ......... BytesMatch, trampolines, WriteJump, thread suspension
//   install.inc .......... InstallThread (settings, logs, checks, patching), DllMain
// The files use the .inc extension (Google style for files meant for textual inclusion): they are
// one compilation unit split for reading, so code order, linkage and the compiled code stay as in
// the single-file builds. They stay one compilation unit by decision 0008 (performance).
//
// MORE
//   ARCHITECTURE.md (components, addresses, safety checks), USAGE.md (settings, hotkeys, logs),
//   CHANGELOG.md (what changed in each version and what testing showed), STYLE_GUIDE.md
//   (development standards). The long version history that used to open this file is in
//   CHANGELOG.md and in the sealed 1.18.3 folder.
//
// Version 1.19.31: patch shadow, the patched-cache builder before going live (PatchShadow=1 in
// this build's X3Perf.ini; ROADMAP R-6, measurement only): as 1.19.30, plus on each compared
// rebuild frame the cache a live patched frame would leave (touched and watched roots walked,
// other cached roots replayed, the rest skipped) and its relevant set, built and timed, then
// checked against the full walk's (pc_ columns; PATCH-KEEP, PATCH-REL, PATCH-WATCH lines). Roots
// seen doing work while neither touched nor cached are watched from then on. Nothing the game
// runs is changed. Built from 1.19.30. One compilation unit by decision 0008.
// Inline assembly, signature tables, the assembly macros and this header are excluded from
// formatting. Runtime text says 1.19.31.
// ===========================================================================================
// clang-format on

#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <share.h>
#include <string.h>
#include <xmmintrin.h>  // v1.2: _mm_prefetch
#include <vector>       // v1.2: COMPARE sequences
#include <intrin.h>     // v1.3.1: __rdtsc
#include <immintrin.h>  // v1.4: _xgetbv (instruction only; no SSE code is generated in this file)
#include "Slerp.h"
#include <sapi.h>  // v1.5: Windows speech
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "sapi.lib")    // v1.5: CLSID_SpVoice / IID_ISpVoice
#pragma comment(lib, "user32.lib")  // v1.2 build fix: GetAsyncKeyState (hotkey)
#pragma comment(lib, "advapi32.lib")  // v1.19.20: RegGetValueA (Windows build)
#pragma comment(lib, "winmm.lib")   // v1.8: timeBeginPeriod (1 ms sleep
                                    // resolution for the sampler)
#include <mmsystem.h>
#include <algorithm>
// v1.2: C4733 warns that VisitSelf writes FS:[0]. That is intended: it rebuilds
// the game's own SEH frame, and the handler (0x5304D0) lives in X3TC.exe, which
// is what Windows checks it against, not this DLL.
#pragma warning(disable : 4733)

// Component files, compiled as one unit in this order (each relies on the ones
// before it).
#include "src/state.inc"
#include "src/walk.inc"
#include "src/key_hints.inc"
#include "src/walk_extras.inc"
#include "src/cached_walk.inc"
#include "src/patch_shadow.inc"
#include "src/math_speech.inc"
#include "src/change_hooks.inc"
#include "src/writer_trace.inc"
#include "src/profiler.inc"
#include "src/census.inc"
#include "src/frame_timing.inc"
#include "src/collision.inc"
#include "src/shots.inc"
#include "src/collide_hook.inc"
#include "src/d3dx_exports.inc"
#include "src/d3dx_profile.inc"
#include "src/d3dx_preskip.inc"
#include "src/d3dx_cache.inc"
#include "src/frame_window.inc"
#include "src/ui.inc"
#include "src/controller.inc"
#include "src/sysinfo.inc"
#include "src/driver.inc"
#include "src/patching.inc"
#include "src/install.inc"
