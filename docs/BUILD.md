# Build

## Toolchain

| Item | Version | Notes |
|---|---|---|
| Compiler | MSVC 19.52.37029 for x86 (Visual Studio) | Recorded 2026-12-14; run `cl` with no arguments to see yours (build.bat hides the banner with `/nologo`) |
| SDK | Windows SDK installed with Visual Studio | |
| Build shell | "x86 Native Tools Command Prompt for VS" | build.bat stops if `cl.exe` is not found |

## Dependencies

None beyond Windows and the MSVC runtime (linked statically with `/MT`). Windows components used at
runtime: kernel32, user32, winmm (beeps), SAPI (speech, optional), XINPUT1_3 (the game's own import).

## Building

1. Open the x86 Native Tools Command Prompt.
2. `cd` to a version folder, for example `C:\X3Logs\X3Perf\1.18.3`.
3. Run `build.bat`.

Output: `X3Perf.dll`, `X3PerfInject.exe`, `SHA256SUMS.txt`.

## Build options

| Flag | Purpose |
|---|---|
| `/O2` | Optimise for speed |
| `/MT` | Static runtime: nothing extra to install |
| `/W3` | Warnings |
| `/EHsc` | Standard library exception model (X3Perf itself throws nothing) |
| `/arch:IA32` | `X3Perf.cpp`, `SlerpPort.cpp`: plain x87, runs on any x86 CPU |
| `/arch:SSE2` | `SlerpSSE2.cpp`: called only if CPUID reports SSE2 |
| `/arch:AVX2` | `SlerpAVX.cpp`: called only if CPUID and Windows report AVX, AVX2 and FMA |
| `/DLL` | X3Perf.dll |

## Build outputs

| File | What it is |
|---|---|
| `X3Perf.dll` | The patch DLL |
| `X3PerfInject.exe` | Loads the DLL into the running game |
| `SHA256SUMS.txt` | SHA-256 of every source and output of this build (see RELEASING.md) |

## Checksums

build.bat hashes every file of the build with `certutil` into `SHA256SUMS.txt`. Check a folder with
`verify.bat <version>` from `C:\X3Logs\X3Perf`.

A file build.bat names but the folder lacks gets no line and no message (KNOWN_ISSUES KI-7). After
building, check that SHA256SUMS.txt lists every file of the build: the 14 files in build.bat's
first list plus each `src\*.inc`.

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| "cl.exe not found" | Ordinary prompt | Use the x86 Native Tools prompt |
| `#error X3PerfInject must be built as 32-bit` | x64 prompt | Use the **x86** prompt |
| Injector: "More than one X3TC.exe" | Two game processes | Close the extra one |
| `warning C4405: 'out': identifier is reserved word` (in `CallOrigSlerp`, 1.5-1.18.3) | A variable named `out` inside inline assembly (also an x86 instruction name) | Harmless; renamed `result` in 1.19, warning gone |
| SHA256SUMS.txt has one file fewer than build.bat lists (often `.clang-format`) | The file is missing from the folder; certutil's error is filtered out | Copy the file in and build again (KI-7) |
| No log after injecting | Injector from another version folder, or game not running | Run the injector from the folder you built |
