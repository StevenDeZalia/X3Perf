@echo off
rem Part of X3Perf by Steven DeZalia: https://github.com/StevenDeZalia/X3Perf
rem MIT licence, Copyright (c) 2026 Steven DeZalia; see LICENSE in the project.
rem Keep this notice in copies and in scripts based on this one.
rem X3Perf hash check (added 2026-12-08).
rem Usage: verify.bat <version>     e.g.  verify.bat 1.5
rem Compares every file listed in <version>\SHA256SUMS.txt with its recorded SHA-256.
rem Prints OK / CHANGED / MISSING per file. Exit code 0 = all match, 1 = problem, 2 = usage.
setlocal
if "%~1"=="" (
  echo Usage: verify.bat ^<version^>   e.g. verify.bat 1.5
  exit /b 2
)
set "X3P_DIR=%~dp0%~1"
if not exist "%X3P_DIR%\SHA256SUMS.txt" (
  echo No SHA256SUMS.txt in "%X3P_DIR%"
  exit /b 2
)
powershell -NoProfile -Command "$d=$env:X3P_DIR; $bad=0; Get-Content -LiteralPath (Join-Path $d 'SHA256SUMS.txt') | Where-Object { $_ -and -not $_.StartsWith('#') } | ForEach-Object { $h,$n = $_ -split '\s+',2; $p = Join-Path $d $n; if (-not (Test-Path -LiteralPath $p)) { Write-Host ('MISSING  ' + $n); $bad++ } elseif ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash -ne $h.ToUpper()) { Write-Host ('CHANGED  ' + $n); $bad++ } else { Write-Host ('OK       ' + $n) } }; if ($bad) { Write-Host ([string]$bad + ' problem(s) in ' + $d); exit 1 } else { Write-Host ('All files match in ' + $d); exit 0 }"
exit /b %ERRORLEVEL%
