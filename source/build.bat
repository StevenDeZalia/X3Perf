@echo off
rem X3Perf 1.19.28. Run from "x86 Native Tools Command Prompt for VS" (32-bit tools).
rem Each file gets only the instruction set it may use:
rem   X3Perf.cpp, SlerpPort.cpp : /arch:IA32 (plain x87, runs on any CPU)
rem   SlerpSSE2.cpp : /arch:SSE2 (called only if CPUID reports SSE2)
rem   SlerpAVX.cpp  : /arch:AVX2 (called only if CPUID + Windows report AVX, AVX2 and FMA)
rem v1.6: after a successful build, writes SHA256SUMS.txt (check later with ..\verify.bat 1.19.28).
rem Part of X3Perf by Steven DeZalia: https://github.com/StevenDeZalia/X3Perf
rem MIT licence, Copyright (c) 2026 Steven DeZalia; see LICENSE in the project.
rem Keep this notice in copies and in scripts based on this one.
where cl >nul 2>nul || (echo cl.exe not found. Open the "x86 Native Tools Command Prompt for VS" and run this again. & exit /b 1)
cd /d "%~dp0"
set CF=/nologo /O2 /MT /W3 /EHsc /c
cl %CF% /arch:IA32 X3Perf.cpp SlerpPort.cpp || exit /b 1
cl %CF% /arch:SSE2 SlerpSSE2.cpp || exit /b 1
cl %CF% /arch:AVX2 SlerpAVX.cpp || exit /b 1
link /nologo /DLL /OUT:X3Perf.dll X3Perf.obj SlerpPort.obj SlerpSSE2.obj SlerpAVX.obj || exit /b 1
cl /nologo /O2 /MT /W3 X3PerfInject.cpp /link /OUT:X3PerfInject.exe || exit /b 1
del /q *.obj *.exp *.lib 2>nul

rem v1.6: hash list of this build (logs are added when the version is sealed)
> SHA256SUMS.txt echo # X3Perf 1.19.28 - SHA-256 of the files in %~dp0 (written by build.bat %date% %time%)
>> SHA256SUMS.txt echo # Check with: ..\verify.bat 1.19.28
rem v1.19.27: plus the player files (QUICKSTART.txt, LICENSE, "Get updates.url")
for %%F in (.clang-format build.bat HOTKEYS.txt README.md Slerp.h SlerpAVX.cpp SlerpFast.inl SlerpPort.cpp SlerpSSE2.cpp X3Perf.cpp X3Perf.dll X3Perf.ini X3PerfInject.cpp X3PerfInject.exe QUICKSTART.txt LICENSE "Get updates.url") do (
  for /f "delims=" %%H in ('certutil -hashfile "%%~F" SHA256 ^| findstr /v ":"') do >> SHA256SUMS.txt echo %%H  %%~F
)
rem v1.19.4: the component files in src\ (X3Perf.cpp includes them)
for %%F in (src\*.inc) do (
  for /f "delims=" %%H in ('certutil -hashfile "%%F" SHA256 ^| findstr /v ":"') do >> SHA256SUMS.txt echo %%H  %%F
)
echo.
echo Built X3Perf.dll and X3PerfInject.exe; hashes in SHA256SUMS.txt
