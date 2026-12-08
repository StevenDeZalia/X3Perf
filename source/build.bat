@echo off
rem Run from "x86 Native Tools Command Prompt for VS 2022" (32-bit tools).
where cl >nul 2>nul || (echo cl.exe not found. Open the "x86 Native Tools Command Prompt for VS 2022" and run this again. & exit /b 1)
cd /d "%~dp0"
cl /nologo /O2 /MT /W3 /EHsc /LD X3Perf.cpp /link /OUT:X3Perf.dll || exit /b 1
cl /nologo /O2 /MT /W3 X3PerfInject.cpp /link /OUT:X3PerfInject.exe || exit /b 1
del /q *.obj *.exp *.lib 2>nul
echo.
echo Built X3Perf.dll and X3PerfInject.exe
