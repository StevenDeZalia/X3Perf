# Compatibility

## Target software

| Program | Version / build | Status |
|---|---|---|
| X3: Terran Conflict | 3.4, Steam (X3TC.exe SHA-256 `17584e39...c612426b4`) | **Supported** (all testing) |
| X3: Terran Conflict | 3.4, GOG (X3TC.exe SHA-256 `681cd6bd...c29558af`) | **Not in the release yet.** The released X3Perf installs nothing on it (its patch sites are at other addresses: the same 3.4 code without Steam). A test build with the GOG addresses, 1.19.28-GOG, passed its desktop short check on 2026-12-24 (every feature installed, 0 safety failures); an overnight run is under way. Planned: one X3Perf.dll for both Steam and GOG (ROADMAP.md S-11), with no separate GOG download before it |
| X3: Terran Conflict | Other versions | **Unsupported** (patch sites will not match; X3Perf installs nothing for features whose bytes differ) |
| X3: Albion Prelude / Farnham's Legacy | any (Steam and GOG checked 2026-12-24) | **Unsupported** (different addresses; RELATED.md, "How the three games' code relates") |

## Operating systems

| OS | Version | Status | Notes |
|---|---|---|---|
| Windows 11 | 24H2 (build 26100) | Supported (tested) | Test laptop; desktop |
| Windows 10 | | Expected | Same APIs; not tested |

## Processors

| CPU | Features used | Status | Tested on |
|---|---|---|---|
| Any x86 / x64 CPU | x87 (main code built `/arch:IA32`) | Expected | |
| With SSE2 | SSE2 rotation maths; prefetch | Expected | |
| With AVX + AVX2 + FMA and OS support (XGETBV) | AVX rotation maths (Auto) | Supported | Intel 12th-gen hybrid (Latitude 7430) |
| Intel hybrid (P-/E-cores) | No affinity changes; E-core share logged | Supported | 7430 (2 P + 8 E); i9-13900KS (8 P + 16 E) |
| AMD Zen | Same paths by CPUID | Expected, untested | |

## Graphics and drivers

| GPU / driver | Status | Notes |
|---|---|---|
| Intel integrated (igd9trinity32 D3D9 driver) | Tested | The driver makes the game thread wait ~0.4 ms per frame (not X3Perf) |
| NVIDIA (RTX 3090 Ti, driver 32.0.16.1088) | Tested | Desktop, 2026-12-22/23; X3Perf does not patch rendering; Present is only timed |
| AMD | Untested | |

## Tested systems

| System | CPU | GPU | OS | Date | Result |
|---|---|---|---|---|---|
| Dell Latitude 7430 | Intel 12th-gen hybrid, 10 cores / 12 threads | Intel integrated | Windows 11 24H2 | 2026-12-07 to 2026-12-14 | All versions; 1.18.2 65.7 h with 0 safety failures |
| Desktop | Intel Core i9-13900KS, 24 cores / 32 threads, 64 GB DDR5-6400 | NVIDIA RTX 3090 Ti | Windows 11 24H2 | 2026-12-22 to 2026-12-23 | 1.19.23 13.8 h whole-mod A/B and 1.19.27 short checks; 0 safety failures |

## Platform references

Microsoft documentation (x86 calling conventions, SEH, MSVC `/arch`), Intel and AMD optimisation
manuals and uops.info for instruction-set behaviour; revisions pinned in STYLE_GUIDE.md.

## Start-up verification

Exe base 0x00400000; exact bytes at every patch site; import slots owned by the expected DLL; CPUID
+ XGETBV for SIMD paths. Any failed check leaves that feature off and logs why (ARCHITECTURE.md).
