# Compatibility

## Target software

| Program | Version / build | Status |
|---|---|---|
| X3: Terran Conflict | 3.4, Steam (X3TC.exe SHA-256 `17584e39...c612426b4`) | **Supported** (all testing) |
| X3: Terran Conflict | Other versions / non-Steam | **Unsupported** (patch sites will not match; X3Perf installs nothing for features whose bytes differ) |
| X3: Albion Prelude / Farnham's Legacy | any | **Unsupported** (different addresses; see RELATED.md for a similar project) |

## Operating systems

| OS | Version | Status | Notes |
|---|---|---|---|
| Windows 11 | 24H2 (build 26100) | Supported (tested) | Test laptop |
| Windows 10 | | Expected | Same APIs; not tested |

## Processors

| CPU | Features used | Status | Tested on |
|---|---|---|---|
| Any x86 / x64 CPU | x87 (main code built `/arch:IA32`) | Expected | |
| With SSE2 | SSE2 rotation maths; prefetch | Expected | |
| With AVX + AVX2 + FMA and OS support (XGETBV) | AVX rotation maths (Auto) | Supported | Intel 12th-gen hybrid (Latitude 7430) |
| Intel hybrid (P-/E-cores) | No affinity changes; E-core share logged | Supported | 7430 (2 P + 8 E) |
| AMD Zen | Same paths by CPUID | Expected, untested | |

## Graphics and drivers

| GPU / driver | Status | Notes |
|---|---|---|
| Intel integrated (igd9trinity32 D3D9 driver) | Tested | The driver makes the game thread wait ~0.4 ms per frame (not X3Perf) |
| NVIDIA / AMD | Untested | X3Perf does not patch rendering; Present is only timed |

## Tested systems

| System | CPU | GPU | OS | Date | Result |
|---|---|---|---|---|---|
| Dell Latitude 7430 | Intel 12th-gen hybrid, 10 cores / 12 threads | Intel integrated | Windows 11 24H2 | 2026-12-07 to 2026-12-14 | All versions; 1.18.2 65.7 h with 0 safety failures |
| Desktop (Intel Core i9-13900KS) | | | | Planned | Not yet tested |

## Platform references

Microsoft documentation (x86 calling conventions, SEH, MSVC `/arch`), Intel and AMD optimisation
manuals and uops.info for instruction-set behaviour; revisions pinned in STYLE_GUIDE.md.

## Start-up verification

Exe base 0x00400000; exact bytes at every patch site; import slots owned by the expected DLL; CPUID
+ XGETBV for SIMD paths. Any failed check leaves that feature off and logs why (ARCHITECTURE.md).
