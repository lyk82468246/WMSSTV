param(
    [string]$Channel = "nightly",
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ArmDir   = Join-Path $RepoRoot "build\out\ARMV4I\$Configuration"
$X86Dir   = Join-Path $RepoRoot "build\out\Win32\$Configuration"
$RelDir   = Join-Path $RepoRoot "build\release"
$StageDir = Join-Path $RepoRoot "tmp\cab_stage"

$CabWiz = "C:\Program Files (x86)\Microsoft Visual Studio 9.0\SmartDevices\SDK\SDKTools\cabwiz.exe"
if (-not (Test-Path $CabWiz)) { throw "cabwiz.exe not found at $CabWiz" }

# Ensure ARMv6 & ARMv7 CeGCC plugins exist if WSL2 CeGCC is available
$ArmV6Dll = Join-Path $ArmDir "wmsstv_dsp_armv6.dll"
$ArmV7Dll = Join-Path $ArmDir "wmsstv_dsp_armv7.dll"
if (-not (Test-Path $ArmV6Dll) -or -not (Test-Path $ArmV7Dll)) {
    Write-Host "CeGCC ARMv6/ARMv7 plugins missing; invoking WSL2 build_plugins_cegcc.sh ..."
    $wslScript = "/mnt/" + ($RepoRoot.Substring(0,1).ToLower()) + ($RepoRoot.Substring(2) -replace '\\','/') + "/scripts/build_plugins_cegcc.sh"
    wsl -e sh $wslScript
}

$armFiles = @(
    (Join-Path $ArmDir "WMSSTV.exe"),
    (Join-Path $ArmDir "wmsstv_dsp_armv5te.dll"),
    $ArmV6Dll,
    (Join-Path $ArmDir "wmsstv_dsp_vfpv2.dll"),
    $ArmV7Dll
)
foreach ($f in $armFiles) {
    if (-not (Test-Path $f)) { throw "Missing required ARM build output: $f" }
}
$x86Files = @(
    (Join-Path $X86Dir "WMSSTV.exe"),
    (Join-Path $X86Dir "wmsstv_dsp_x86_fp.dll")
)
foreach ($f in $x86Files) {
    if (-not (Test-Path $f)) { throw "Missing required Win32 build output: $f" }
}

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
New-Item -ItemType Directory -Force -Path $StageDir | Out-Null
New-Item -ItemType Directory -Force -Path $RelDir   | Out-Null

# Stage CAB payload + ASCII CRLF .inf
foreach ($f in $armFiles) { Copy-Item $f $StageDir }
Copy-Item (Join-Path $RepoRoot "LICENSE") (Join-Path $StageDir "LICENSE.txt")
Copy-Item (Join-Path $RepoRoot "THIRD_PARTY_NOTICES.md") (Join-Path $StageDir "THIRD_PARTY_NOTICES.txt")
$infSrc = [IO.File]::ReadAllText((Join-Path $RepoRoot "packaging\wmsstv.inf"), [Text.Encoding]::ASCII) -replace "`r?`n", "`r`n"
$infStage = Join-Path $StageDir "wmsstv.inf"
[IO.File]::WriteAllText($infStage, $infSrc, [Text.Encoding]::ASCII)

Write-Host "=== Running cabwiz.exe ==="
$errLog = Join-Path $StageDir "cabwiz.err"
& $CabWiz $infStage /dest $StageDir /err $errLog
if ($LASTEXITCODE -ne 0) {
    if (Test-Path $errLog) { Get-Content $errLog }
    throw "cabwiz.exe failed with exit code $LASTEXITCODE"
}
$rawCab = Join-Path $StageDir "wmsstv.CAB"
if (-not (Test-Path $rawCab)) { $rawCab = Join-Path $StageDir "wmsstv.cab" }
$finalCab = Join-Path $RelDir "wmsstv-${Channel}-armv4i.cab"
if (Test-Path $finalCab) { Remove-Item -Force $finalCab }
Move-Item $rawCab $finalCab

# Build portable ZIP packages (fixed nightly names following Positron convention)
$armZip = Join-Path $RelDir "wmsstv-${Channel}-wm-ce5-portable.zip"
$x86Zip = Join-Path $RelDir "wmsstv-${Channel}-win32-desktop.zip"
if (Test-Path $armZip) { Remove-Item -Force $armZip }
if (Test-Path $x86Zip) { Remove-Item -Force $x86Zip }

$armZipItems = @($armFiles + (Join-Path $StageDir "LICENSE.txt") + (Join-Path $StageDir "THIRD_PARTY_NOTICES.txt"))
Compress-Archive -Path $armZipItems -DestinationPath $armZip -CompressionLevel Optimal

$x86ZipItems = @($x86Files + (Join-Path $StageDir "LICENSE.txt") + (Join-Path $StageDir "THIRD_PARTY_NOTICES.txt"))
Compress-Archive -Path $x86ZipItems -DestinationPath $x86Zip -CompressionLevel Optimal

# Write SHA256SUMS.txt
$shaPath = Join-Path $RelDir "SHA256SUMS.txt"
$lines = @()
foreach ($art in @($finalCab, $armZip, $x86Zip)) {
    $h = (Get-FileHash -Path $art -Algorithm SHA256).Hash.ToLower()
    $lines += ("{0}  {1}" -f $h, (Split-Path $art -Leaf))
}
[IO.File]::WriteAllLines($shaPath, $lines, [Text.Encoding]::ASCII)

Write-Host "`n=== Release Artifacts Ready ($RelDir) ==="
Get-Item $finalCab, $armZip, $x86Zip, $shaPath | Select-Object Name, Length
Write-Host "`n--- SHA256SUMS.txt ---"
Get-Content $shaPath
