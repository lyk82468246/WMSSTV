<#
.SYNOPSIS
    Build WMSSTV (Win32 x86) and sstv_bench via Visual Studio 2008 and run host self-tests.
#>
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Release",

    [ValidateSet("Build", "Rebuild", "Clean")]
    [string]$Action = "Build",

    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$slnPath  = Join-Path $repoRoot "build\vs2008\WMSSTV.sln"
$outDir   = Join-Path $repoRoot ("build\out\Win32\" + $Configuration)
$logDir   = Join-Path $repoRoot "tmp"
$logFile  = Join-Path $logDir ("build-x86-" + $Configuration.ToLower() + ".log")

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

$vsRoot = Find-VS2008Root
$devenv = Join-Path $vsRoot "Common7\IDE\devenv.com"

New-Item -ItemType Directory -Force -Path $logDir | Out-Null
if (Test-Path $logFile) { Remove-Item -Force $logFile }

# VS2008 does not reliably track RCDATA files (.lang); invalidate stale .res if any .lang is newer.
$resObj = Join-Path $repoRoot ("build\out\obj\WMSSTV\Win32\" + $Configuration + "\wmsstv_win32.res")
if (Test-Path $resObj) {
    $resTime = (Get-Item $resObj).LastWriteTimeUtc
    $newer = Get-ChildItem (Join-Path $repoRoot "resources\lang\*.lang") -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTimeUtc -gt $resTime }
    if ($newer) { Remove-Item -Force $resObj }
}

Write-Host "=== WMSSTV Win32 (x86) $Action [$Configuration] ==="
Write-Host "VS2008  : $devenv"
Write-Host "Solution: $slnPath"
Write-Host "Log     : $logFile"

& $devenv $slnPath ("/" + $Action) ($Configuration + "|Win32") /Out $logFile
$buildExit = $LASTEXITCODE

if ($buildExit -ne 0) {
    throw "VS2008 Win32 $Action failed with exit code $buildExit. See $logFile"
}

if ($Action -eq "Clean") {
    Write-Host "Clean completed."
    exit 0
}

$mainExe  = Join-Path $outDir "WMSSTV.exe"
$benchExe = Join-Path $outDir "sstv_bench.exe"

if (-not (Test-Path $mainExe))  { throw "Missing expected binary: $mainExe" }
if (-not (Test-Path $benchExe)) { throw "Missing expected binary: $benchExe" }

Write-Host ""
Write-Host "Built binaries:"
Get-Item $mainExe, $benchExe | ForEach-Object { Write-Host ("  {0} ({1} bytes)" -f $_.FullName, $_.Length) }

if (-not $SkipTests) {
    Write-Host ""
    Write-Host "=== Running sstv_bench.exe ==="
    & $benchExe
    $testExit = $LASTEXITCODE
    if ($testExit -ne 0) {
        throw "sstv_bench.exe failed with exit code $testExit"
    }
}

Write-Host ""
Write-Host "=== Win32 x86 build & verification PASSED ==="
exit 0
