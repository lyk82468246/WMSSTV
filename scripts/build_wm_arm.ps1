<#
.SYNOPSIS
    Build WMSSTV for Windows Mobile 6 Professional SDK (ARMV4I) via Visual Studio 2008
    and verify PE binary compliance (Machine, Subsystem 5.00, Forbidden Imports).
#>
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("Build", "Rebuild", "Clean")]
    [string]$Action = "Build"
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$slnPath  = Join-Path $repoRoot "build\vs2008\WMSSTV.sln"
$platform = "Windows Mobile 6 Professional SDK (ARMV4I)"
$outDir   = Join-Path $repoRoot ("build\out\ARMV4I\" + $Configuration)
$logDir   = Join-Path $repoRoot "tmp"
$logFile  = Join-Path $logDir ("build-arm-" + $Configuration.ToLower() + ".log")

function Find-VS2008Root {
    $candidates = @()
    if ($env:VS90COMNTOOLS) {
        $candidates += (Split-Path -Parent (Split-Path -Parent $env:VS90COMNTOOLS))
    }
    $candidates += "C:\Program Files (x86)\Microsoft Visual Studio 9.0"
    $candidates += "C:\Program Files\Microsoft Visual Studio 9.0"
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c "Common7\IDE\devenv.com"))) {
            return $c
        }
    }
    throw "Visual Studio 2008 (devenv.com) not found. Install VS2008 or set VS90COMNTOOLS."
}

$vsRoot  = Find-VS2008Root
$devenv  = Join-Path $vsRoot "Common7\IDE\devenv.com"
$dumpbin = Join-Path $vsRoot "VC\bin\dumpbin.exe"

New-Item -ItemType Directory -Force -Path $logDir | Out-Null
if (Test-Path $logFile) { Remove-Item -Force $logFile }

# VS2008 does not reliably track RCDATA files (.lang); invalidate stale .res if any .lang is newer.
$resObj = Join-Path $repoRoot ("build\out\obj\WMSSTV\ARMV4I\" + $Configuration + "\wmsstv_ce.res")
if (Test-Path $resObj) {
    $resTime = (Get-Item $resObj).LastWriteTimeUtc
    $newer = Get-ChildItem (Join-Path $repoRoot "resources\lang\*.lang") -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTimeUtc -gt $resTime }
    if ($newer) { Remove-Item -Force $resObj }
}

Write-Host "=== WMSSTV ARMV4I $Action [$Configuration|$platform] ==="
Write-Host "VS2008  : $devenv"
Write-Host "Solution: $slnPath"
Write-Host "Log     : $logFile"

& $devenv $slnPath ("/" + $Action) ($Configuration + "|" + $platform) /Out $logFile
$buildExit = $LASTEXITCODE

if ($buildExit -ne 0) {
    throw "VS2008 ARMV4I $Action failed with exit code $buildExit. See $logFile"
}

if ($Action -eq "Clean") {
    Write-Host "Clean completed."
    exit 0
}

$armExe = Join-Path $outDir "WMSSTV.exe"
if (-not (Test-Path $armExe)) {
    throw "Missing expected ARM binary: $armExe"
}

Write-Host ""
Write-Host ("Built binary: {0} ({1} bytes)" -f $armExe, (Get-Item $armExe).Length)

# Run dumpbin compliance gate
$env:PATH = (Join-Path $vsRoot "Common7\IDE") + ";" + (Join-Path $vsRoot "VC\bin") + ";" + $env:PATH

Write-Host ""
Write-Host "=== Running PE Binary Compliance Gate (dumpbin) ==="
$headersOut = (& $dumpbin /headers $armExe | Out-String)
$importsOut = (& $dumpbin /imports $armExe | Out-String)

$machineLine   = ($headersOut -split "`r?`n" | Select-String -Pattern "machine \(" | Select-Object -First 1).ToString().Trim()
$subsysVerLine = ($headersOut -split "`r?`n" | Select-String -Pattern "subsystem version" | Select-Object -First 1).ToString().Trim()
$subsysLine    = ($headersOut -split "`r?`n" | Select-String -Pattern "subsystem \(" | Select-Object -First 1).ToString().Trim()

Write-Host "  $machineLine"
Write-Host "  $subsysVerLine"
Write-Host "  $subsysLine"

$importedDlls = @()
foreach ($line in ($importsOut -split "`r?`n")) {
    if ($line -match '^\s+([A-Za-z0-9_\-\.]+\.dll)\s*$') {
        $importedDlls += $Matches[1]
    }
}
Write-Host ("  Imported DLLs: " + ($importedDlls -join ", "))

$failures = @()
if ($machineLine -notmatch "(Thumb|ARM)") {
    $failures += "Machine is not ARM/Thumb: $machineLine"
}
if ($subsysVerLine -notmatch "5\.00\s+subsystem version") {
    $failures += "Subsystem version is not 5.00: $subsysVerLine"
}
if ($subsysLine -notmatch "Windows CE GUI") {
    $failures += "Subsystem is not Windows CE GUI: $subsysLine"
}

$forbidden = @("AYGSHELL.dll", "IMAGING.dll", "MSVCR90.dll", "MSVCR90D.dll", "MSVCP90.dll", "MSVCP90D.dll", "MFC90U.dll", "MFC90UD.dll")
foreach ($dll in $importedDlls) {
    foreach ($bad in $forbidden) {
        if ($dll -ieq $bad) {
            $failures += "Forbidden static DLL import found: $dll"
        }
    }
}
if (-not ($importedDlls | Where-Object { $_ -ieq "COREDLL.dll" })) {
    $failures += "Expected COREDLL.dll import not found."
}

if ($failures.Count -gt 0) {
    foreach ($f in $failures) { Write-Error $f }
    throw "ARM binary compliance check FAILED ($($failures.Count) violation(s))."
}

foreach ($plugName in @("wmsstv_dsp_armv5te.dll", "wmsstv_dsp_vfpv2.dll")) {
    $plugPath = Join-Path $outDir $plugName
    if (-not (Test-Path $plugPath)) { throw "Missing expected ARM plugin DLL: $plugPath" }
    $ph = (& $dumpbin /headers $plugPath | Out-String)
    $pi = (& $dumpbin /imports $plugPath | Out-String)
    $pm = ($ph -split "`r?`n" | Select-String -Pattern "machine \(" | Select-Object -First 1).ToString().Trim()
    $pv = ($ph -split "`r?`n" | Select-String -Pattern "subsystem version" | Select-Object -First 1).ToString().Trim()
    $pdlls = @()
    foreach ($line in ($pi -split "`r?`n")) {
        if ($line -match '^\s+([A-Za-z0-9_\-\.]+\.dll)\s*$') { $pdlls += $Matches[1] }
    }
    Write-Host ("  Plugin {0} ({1} B): {2} | {3} | Imports: {4}" -f $plugName, (Get-Item $plugPath).Length, $pm, $pv, ($pdlls -join ", "))
    if ($pm -notmatch "(Thumb|ARM)") { throw "Plugin $plugName wrong machine: $pm" }
    if ($pv -notmatch "5\.00\s+subsystem version") { throw "Plugin $plugName subsystem != 5.00: $pv" }
    if ($pdlls.Count -ne 1 -or $pdlls[0] -ine "COREDLL.dll") { throw "Plugin $plugName must import COREDLL.dll only, got: $($pdlls -join ', ')" }
}

Write-Host ""
Write-Host "=== WM ARMV4I build & compliance verification PASSED ==="
exit 0
