# Development standards

X3Perf follows the project template's standards stack. This file records the project's choices,
its current state against the standards, and the plan to close the gap.

## The standards

| Standard | Kind | Used as |
|---|---|---|
| Project guidelines (this file, [CONTRIBUTING.md](../CONTRIBUTING.md)) | Rules | **Highest priority**: preserve the game's behaviour, prove before switching on, fall back on doubt |
| [Microsoft C++ / Windows documentation](https://learn.microsoft.com/cpp/) | Platform facts | **Constraint**: x86 calling conventions (`__stdcall`, `__cdecl`, `__thiscall` as the game uses them), SEH, MSVC options |
| [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/) | Rules | **Rule**, except where settled below |
| [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) | Rules | **Rule**, except where settled below |
| [Intel Optimization Reference Manual](https://www.intel.com/content/www/us/en/developer/articles/technical/intel64-and-ia32-architectures-optimization.html) | Reference | Evidence for a hypothesis (the test laptop is Intel hybrid) |
| [AMD Software Optimization Guides](https://docs.amd.com/) | Reference | Evidence for a hypothesis (no AMD system tested yet) |
| [Agner Fog, Software optimization resources](https://www.agner.org/optimize/) | Reference | Evidence for a hypothesis; also the x87/x86 calling-convention notes |
| [uops.info](https://uops.info/) | Reference | Evidence for a hypothesis (instruction costs per microarchitecture) |

## Order of precedence

1. Project safety. 2. Platform constraints. 3. C++ Core Guidelines. 4. Google style. 5. CPU
references, overridden by measurement on our hardware.

## Settled conflicts

| Topic | This project | Why |
|---|---|---|
| C++ exceptions | **None.** Built with `/EHsc` only because the standard library needs it; no `throw` in X3Perf code. | The game is not built for exceptions crossing it |
| SEH (`__try`) | **Only around reads of game memory** (18 uses). Each protects one read or walk; on an exception the feature returns to the game's code. | A bad pointer must never crash the game |
| Raw pointers | **Game memory is read through the `RD()` accessor** (to become a typed inline function in 1.19); X3Perf's own data uses arrays and `std::vector`. | Game memory is never ours to own |
| GSL types | Standard library only. | No extra dependency |
| Global variable prefix | **Keep `g_`** with Google's `snake_case` (`g_col_last_objs`). Google has no prefix rule for globals; the prefix marks shared game-thread state at a glance in a 5,000-line file of hooks. | Readability of injected code |
| Static objects with destructors | **Target: follow Google.** Currently ~11 global `std::vector`s; to become allocate-once pointers in 1.19. | Destruction order at DLL unload |
| Macros that generate code | **`KEY_STUB` and `CHG_STUB` stay macros**: they stamp out naked assembly stubs per index, which templates cannot produce; `WIN32_LEAN_AND_MEAN` must be a macro by definition. | Language limits |
| Inline assembly / naked functions | **Allowed for hooks only** (58 places), each documented in ARCHITECTURE.md. | Must match the game's registers and stack exactly |
| Windows types | **At API and game-memory boundaries**; `<cstdint>` elsewhere (target for 1.19). | Readability; Microsoft's guidance |
| Separate compilation (`.h` / `.cc` per component) | **Not followed: one compilation unit** (`X3Perf.cpp` includes `src\*.inc` in order), **no link-time code generation** (decision 0008). | Performance first: LTCG cost ~6% in the collision pass in battle (1.19.6, 1.19.7); without it a split would lose inlining in hot code |

## Pinned versions

| Standard | Revision / date aligned with |
|---|---|
| Google C++ Style Guide | Web edition as read 2026-12-14 (not versioned) |
| C++ Core Guidelines | Web edition as read 2026-12-14 (not versioned) |
| Microsoft C++ (compiler) | MSVC 19.52.37029 for x86 (recorded 2026-12-14 from the `cl` banner; builds 1.18.3 onward) |
| C++ language standard | MSVC default (no `/std:` flag in build.bat, which means C++14). Decide in 1.19 |
| Intel Optimization Reference Manual | Not yet cited by any change; record the revision when first used |
| AMD Software Optimization Guide | Not yet used (no AMD system tested) |
| Agner Fog manuals | Not yet cited; record the manual date when first used |
| uops.info | Not yet cited |

## Tooling

| Tool | Configuration | State |
|---|---|---|
| clang-format | `.clang-format` (Google, 80 columns, `SortIncludes: Never`) | **Applied from 1.19.1**; assembly and aligned tables inside `// clang-format off` / `on` |
| clang-tidy | `google-*`, `cppcoreguidelines-*`, `bugprone-*`, `performance-*` | Not yet run |
| MSVC Code Analysis | `/analyze` with the Core Guidelines checker | Not yet run |
| clang syntax check | `clang++ -fsyntax-only` with stub Windows headers | Used for every change (development environment) |

## Current state vs the standards

As of 1.18.3 the code predates these standards:

| Area | Now | Target |
|---|---|---|
| Comments | **Done in 1.19:** file header and section map, a comment on every function, hook contracts; history moved to CHANGELOG.md | |
| Layout | **1.19.4:** `X3Perf.cpp` (header, file map) plus 21 component files in `src\` (`.inc`, Google's extension for files meant for textual inclusion), one compilation unit. **Final: kept as one compilation unit by decision 0008** (performance exception: link-time code generation, needed to split without losing inlining, made battles slower in 1.19.6 / 1.19.7) | `.h`/`.cc` per component (walk, maths, collision, controller, shots, profiler, logging, install, UI); history only in CHANGELOG.md |
| Formatting | **Done in 1.19.1:** clang-format Google, 80 columns; 28 regions excluded (inline assembly, signature tables, assembly macros) | |
| Naming | **1.19.1:** globals `g_snake_case`, constants and enumerators `kName`. **1.19.2:** locals, parameters and struct members `snake_case` (names from the compiler's declaration list, so Windows / game fields are untouched). **1.19.3:** macros became typed constants and inline functions; three kept on purpose (see exceptions) | Google throughout |
| Casts | **Done in 1.19.5:** all 299 C-style casts replaced; `static_cast` for number conversions and `void*` to typed pointers, `reinterpret_cast` for game addresses, function addresses and unrelated pointer types | |
| Macros | **1.19.3:** 25 replaced (`constexpr` constants with the old literal types; `RD()` -> `GameDword()`, `KT()` -> `KeyTime()`); kept: `WIN32_LEAN_AND_MEAN`, `KEY_STUB`, `CHG_STUB` | |

**Plan:** a style-only release (1.19) with no behaviour change, made in stages (format, names, casts,
file split). After each stage the compiled code of the hot paths (cached walk, key hints, rotation
maths, collision scan) is compared with 1.18.3, then a calm + battle test confirms timings and
safety counters. Done through 1.19.5; separate compilation was dropped for speed (decision 0008).

## Stable references and reproducible builds

Nothing may depend on where code sits in a file (adopted 2026-12-14, after the 1.19 comment pass).
State in 1.19: no `__LINE__` / `__FILE__` / `__DATE__` / `__TIME__` / `__COUNTER__`; documents
refer to functions by name. Two kinds of `goto` remain, both in the collision scan (`SkipFrom`
handing a pair over, the compact-record scan leaving its loop as "not certain"); they jump to
named labels inside one function and will be reviewed in a later stage with a timing check.
Inline-assembly labels in hooks are local names, not line numbers.

- **Refer to code by name, never by line number:** in documents, comments, logs, issue reports,
  tests and review notes, name the function, constant or file section ("CallOrigSlerp", not
  "line 1644"). A line number is acceptable only inside a quoted compiler message, with the
  function named next to it.
- **No source-position macros in shipped code:** `__LINE__`, `__FILE__`, `__DATE__`, `__TIME__`
  and `__COUNTER__` make the build output change when unrelated lines move or when it is rebuilt.
  Diagnostics that need a location use a fixed name string instead.
- **No line-number or address jumps in our own code:** C++ `goto` only where a decision record
  justifies it (for example leaving nested loops in a measured hot path), always to a named label;
  structured code is the default (C++ Core Guidelines ES.76).
- **Know what the compiler encodes from source positions.** MSVC names lambdas after their
  position, so moving lines can reorder template functions in the binary without changing any
  instruction. "Identical build" checks therefore compare instructions (addresses normalised),
  not raw bytes; a byte-identical check is a bonus, not the requirement.
- **Comment-only and formatting-only changes are verified, not assumed:** rebuild and compare the
  compiled code with the previous release before calling them behaviour-neutral.

## Project settings

| Setting | Value | Reason |
|---|---|---|
| Line length | 80 (Google default), applied in 1.19.1 | 42 longer lines remain, all inside excluded regions |
| Include order | Kept as written (`SortIncludes: Never`) | `windows.h` must come before the other Windows headers |
| File extensions | `.cpp` for the compiled files (`X3Perf.cpp`, `Slerp*.cpp`, `X3PerfInject.cpp`), `.inc` for the component files that `X3Perf.cpp` includes (`src\*.inc`, 1.19.4), `.h` / `.inl` for the maths headers | The `.cc` / `.h` split planned in 1.19 was dropped with decision 0008 (one compilation unit); build.bat names these files |
| Text files | Plain ASCII, LF line endings, for every source, `build.bat`, `README.md`, `HOTKEYS.txt` and `X3Perf.ini`; only `SHA256SUMS.txt` has CRLF (certutil writes it, and lines added at sealing keep it) | Any change of bytes changes a file's SHA-256; the voice and the logs take plain ASCII (checked 2026-12-24: all files of 1.19.30) |
| Instruction sets | Main code `/arch:IA32`; `SlerpSSE2.cpp` `/arch:SSE2`; `SlerpAVX.cpp` `/arch:AVX2` | Each file only uses what the CPU check allows |

## Performance code

- Every optimisation cites its measurement in CHANGELOG.md / PERFORMANCE.md.
- CPU-specific paths are gated on CPUID + XGETBV and keep the plain path.
- Hot loops carry a comment on why they look the way they do (prefetch distances, record layouts).

## Naming of external facts

Game addresses, signatures and offsets are named constants (`ADDR_COLLIDE`, `SIG_XINPUT_THUNK`; from
1.19 `kAddrCollide`), each with a comment: what it is, how it was found (disassembly, Ghidra, trace),
and that it is for X3TC 3.4 Steam.
