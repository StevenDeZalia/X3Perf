@echo off
rem X3Perf build comparison (added 2026-12-14). Usage: compare.bat <version A> <version B>
rem e.g.  compare.bat 1.18.3 1.19   - compares the compiled code of X3Perf.dll and X3PerfInject.exe.
if "%~2"=="" ( echo Usage: compare.bat ^<version A^> ^<version B^>   e.g. compare.bat 1.18.3 1.19 & exit /b 2 )
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0compare.ps1" -A "%~1" -B "%~2"
exit /b %ERRORLEVEL%
