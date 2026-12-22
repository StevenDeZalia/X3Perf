# compare.ps1 - compares the compiled code of two X3Perf builds, section by section (added 2026-12-14).
# Part of X3Perf by Steven DeZalia: https://github.com/StevenDeZalia/X3Perf
# MIT licence, Copyright (c) 2026 Steven DeZalia; see LICENSE in the project.
# Keep this notice in copies and in scripts based on this one.
# Usage (from C:\X3Logs\X3Perf):  compare.bat 1.18.3 1.19
# For X3Perf.dll and X3PerfInject.exe in both folders it prints, per PE section, IDENTICAL or the
# number of differing bytes and where they are. The PE header always differs (build time stamp) and
# is not compared. A comments-only change should show .text (the machine code) IDENTICAL.
# 2026-12-14: if .text differs, a second check disassembles both files (dumpbin, found on PATH or
# through Visual Studio's vswhere, so any prompt works), replaces every address inside .text with ADDR and compares the instructions as a
# multiset. "SAME INSTRUCTIONS, different order" means only the layout moved: MSVC names lambdas
# (and their std::sort copies) after their source position, so moving lines can reorder functions.
# Third level: if instructions still differ, addresses of global data are normalised too; a match
# means only the placement of global variables changed (renaming globals reorders MSVC's data).
param([Parameter(Mandatory=$true)][string]$A, [Parameter(Mandatory=$true)][string]$B)
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
function Get-Sections([string]$path) {
    $b = [IO.File]::ReadAllBytes($path)
    $pe = [BitConverter]::ToInt32($b, 0x3C)
    $n = [BitConverter]::ToUInt16($b, $pe + 6)
    $opt = [BitConverter]::ToUInt16($b, $pe + 20)
    $table = $pe + 24 + $opt
    $list = @{}
    $script:imageBase = [BitConverter]::ToUInt32($b, $pe + 24 + 28)
    $script:imageSize = [BitConverter]::ToUInt32($b, $pe + 24 + 56)
    for ($i = 0; $i -lt $n; $i++) {
        $o = $table + 40 * $i
        $name = [Text.Encoding]::ASCII.GetString($b, $o, 8).TrimEnd([char]0)
        $vsize = [BitConverter]::ToUInt32($b, $o + 8)
        $rsize = [BitConverter]::ToUInt32($b, $o + 16)
        $ptr = [BitConverter]::ToUInt32($b, $o + 20)
        $size = [Math]::Min($vsize, $rsize)
        $data = New-Object byte[] $size
        [Array]::Copy($b, $ptr, $data, 0, $size)
        $list[$name] = $data
        if ($name -eq '.text') { $script:textLo = [uint64]$script:imageBase + [BitConverter]::ToUInt32($b, $o + 12); $script:textHi = $script:textLo + $vsize }
    }
    return $list
}
# Fast part of the instruction check, compiled once per run (Windows PowerShell 5.1 has the C# compiler).
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Text.RegularExpressions;
public static class X3PerfCompare {
    static readonly Regex Line = new Regex(@"^\s+[0-9A-F]{8}: (.*)$", RegexOptions.Compiled);
    static readonly Regex Hex = new Regex(@"\b([0-9A-F]{8})h?\b", RegexOptions.Compiled);
    static readonly Regex Space = new Regex(@"\s+", RegexOptions.Compiled);
    public static Dictionary<string, int> Count(string[] lines, ulong lo, ulong hi) { return Count(lines, lo, hi, 0, 0); }
    // imgLo..imgHi > 0: addresses anywhere else in the image (global data) become DATA as well.
    public static Dictionary<string, int> Count(string[] lines, ulong lo, ulong hi, ulong imgLo, ulong imgHi) {
        var counts = new Dictionary<string, int>();
        foreach (var l in lines) {
            if (l == null) continue;
            var m = Line.Match(l);
            if (!m.Success) continue;
            string ins = Hex.Replace(m.Groups[1].Value.Trim(), x => {
                ulong v = Convert.ToUInt64(x.Groups[1].Value, 16);
                if (v >= lo && v < hi) return "ADDR";
                if (imgHi > 0 && v >= imgLo && v < imgHi) return "DATA";
                return x.Value;
            });
            ins = Space.Replace(ins, " ");
            int c; counts.TryGetValue(ins, out c); counts[ins] = c + 1;
        }
        return counts;
    }
    public static bool Same(Dictionary<string, int> a, Dictionary<string, int> b) {
        if (a.Count != b.Count) return false;
        foreach (var kv in a) { int v; if (!b.TryGetValue(kv.Key, out v) || v != kv.Value) return false; }
        return true;
    }
    public static long Total(Dictionary<string, int> a) { long n = 0; foreach (var v in a.Values) n += v; return n; }
}
'@
# dumpbin: from PATH (x86 Native Tools prompt), else located through Visual Studio's vswhere.
function Find-Dumpbin {
    $c = Get-Command dumpbin -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $vsw = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path -LiteralPath $vsw)) { return $null }
    $found = & $vsw -latest -products * -find 'VC\Tools\MSVC\**\bin\Hostx86\x86\dumpbin.exe' 2>$null | Select-Object -First 1
    if (-not $found) { $found = & $vsw -latest -products * -find 'VC\Tools\MSVC\**\bin\Hostx64\x86\dumpbin.exe' 2>$null | Select-Object -First 1 }
    return $found
}
$script:dumpbin = Find-Dumpbin
function Get-InstructionSet([string]$path, [bool]$data = $false) {
    Get-Sections $path | Out-Null
    $lines = [string[]](& $script:dumpbin /nologo /disasm:nobytes $path 2>$null)
    if ($data) { return [X3PerfCompare]::Count($lines, [uint64]$script:textLo, [uint64]$script:textHi, [uint64]$script:imageBase, [uint64]$script:imageBase + $script:imageSize) }
    return [X3PerfCompare]::Count($lines, [uint64]$script:textLo, [uint64]$script:textHi)
}
$bad = 0
$layoutOnly = 0
$script:dataMoved = 0
foreach ($file in @('X3Perf.dll', 'X3PerfInject.exe')) {
    $pa = Join-Path (Join-Path $root $A) $file
    $pb = Join-Path (Join-Path $root $B) $file
    if (-not (Test-Path -LiteralPath $pa) -or -not (Test-Path -LiteralPath $pb)) { Write-Host "$file : missing in one folder"; $bad++; continue }
    Write-Host "== $file  ($A vs $B)"
    $sa = Get-Sections $pa; $sb = Get-Sections $pb
    foreach ($name in (@($sa.Keys) + @($sb.Keys) | Sort-Object -Unique)) {
        if (-not $sa.ContainsKey($name) -or -not $sb.ContainsKey($name)) { Write-Host ("  {0,-8} only in one build" -f $name); $bad++; continue }
        $x = $sa[$name]; $y = $sb[$name]
        if ($x.Length -ne $y.Length) { Write-Host ("  {0,-8} DIFFERENT size ({1} vs {2} bytes)" -f $name, $x.Length, $y.Length); $bad++; continue }
        $diff = New-Object System.Collections.Generic.List[int]
        for ($k = 0; $k -lt $x.Length; $k++) { if ($x[$k] -ne $y[$k]) { $diff.Add($k) } }
        if ($diff.Count -eq 0) { Write-Host ("  {0,-8} IDENTICAL ({1} bytes)" -f $name, $x.Length) }
        else {
            $first = ($diff | Select-Object -First 12 | ForEach-Object { '0x{0:X}' -f $_ }) -join ' '
            Write-Host ("  {0,-8} {1} bytes differ of {2}; first at {3}" -f $name, $diff.Count, $x.Length, $first)
            if ($name -eq '.text') {
                if (-not $script:dumpbin) { Write-Host "           (dumpbin not found: install the Visual Studio C++ tools, or run from the x86 Native Tools prompt)"; $bad++ }
                else {
                    $ia = Get-InstructionSet $pa; $ib = Get-InstructionSet $pb
                    $same = [X3PerfCompare]::Same($ia, $ib)
                    $n = [X3PerfCompare]::Total($ia)
                    if ($same) { Write-Host ("           SAME INSTRUCTIONS ({0}), different order: layout only" -f $n); $layoutOnly++ }
                    else {
                        $da = Get-InstructionSet $pa $true; $db = Get-InstructionSet $pb $true
                        if ([X3PerfCompare]::Same($da, $db)) {
                            Write-Host ("           SAME INSTRUCTIONS ({0}); some global variables are at different addresses" -f $n)
                            Write-Host "           (renamed or added globals change MSVC's data layout; logic unchanged)"
                            $script:dataMoved++; $layoutOnly++
                        } else { Write-Host "           instructions DIFFER"; $bad++ }
                    }
                }
            }
        }
    }
}
if ($bad) { Write-Host "Machine code (.text) differs."; exit 1 }
if ($script:dataMoved) { Write-Host "Same machine instructions in both builds; some global variables moved (data layout only). A quick in-game smoke test is advisable."; exit 0 }
if ($layoutOnly) { Write-Host "Same machine instructions in both builds; only the order of some functions differs. A few differing bytes in .rdata are expected (build time stamps)."; exit 0 }
Write-Host "Machine code (.text) identical in both files. A few differing bytes in .rdata are expected (build time stamps)."
exit 0
