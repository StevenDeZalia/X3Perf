@echo off
rem X3Perf 1.4. Run from "x86 Native Tools Command Prompt for VS" (32-bit tools).
rem Each file gets only the instruction set it may use:
rem   X3Perf.cpp, SlerpPort.cpp : /arch:IA32 (plain x87, runs on any CPU)
rem   SlerpSSE2.cpp, SlerpSSE41.cpp : /arch:SSE2 (called only if CPUID reports SSE2 / SSE4.1)
rem   SlerpAVX.cpp : /arch:AVX2 (called only if CPUID + Windows report AVX, AVX2 and FMA)
where cl >nul 2>nul || (echo cl.exe not found. Open the "x86 Native Tools Command Prompt for VS" and run this again. & exit /b 1)
cd /d "%~dp0"
set CF=/nologo /O2 /MT /W3 /EHsc /c
cl %CF% /arch:IA32 X3Perf.cpp SlerpPort.cpp || exit /b 1
cl %CF% /arch:SSE2 SlerpSSE2.cpp SlerpSSE41.cpp || exit /b 1
cl %CF% /arch:AVX2 SlerpAVX.cpp || exit /b 1
link /nologo /DLL /OUT:X3Perf.dll X3Perf.obj SlerpPort.obj SlerpSSE2.obj SlerpSSE41.obj SlerpAVX.obj || exit /b 1
cl /nologo /O2 /MT /W3 X3PerfInject.cpp /link /OUT:X3PerfInject.exe || exit /b 1
del /q *.obj *.exp *.lib 2>nul
echo.
echo Built X3Perf.dll and X3PerfInject.exe
