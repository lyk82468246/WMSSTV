param(
    [string]$Channel = "nightly",
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$RelDir   = Join-Path $RepoRoot "build\release"
$VerHdr   = Join-Path $RepoRoot "src\common\version_info.h"

# Require clean worktree so tag/release always matches exact committed source
$dirty = git -C $RepoRoot status --porcelain
if (-not [string]::IsNullOrWhiteSpace(($dirty -join ""))) {
    throw "Working tree is not clean. Commit and push all changes before publishing '$Channel'."
}

$commit    = (git -C $RepoRoot rev-parse HEAD).Trim()
$shortSha  = (git -C $RepoRoot rev-parse --short HEAD).Trim()
$hdrText   = Get-Content -Raw $VerHdr
$calVer    = if ($hdrText -match 'WMSSTV_VER_STRING\s+"([^"]+)"')     { $Matches[1] } else { (Get-Date -Format "yyyy.MM.dd.01") }
$buildDate = if ($hdrText -match 'WMSSTV_VER_BUILD_DATE\s+"([^"]+)"') { $Matches[1] } else { (Get-Date -Format "yyyy-MM-dd") }
$utcNow    = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")

$cabAsset  = Join-Path $RelDir "wmsstv-${Channel}-armv4i.cab"
$armZip    = Join-Path $RelDir "wmsstv-${Channel}-wm-ce5-portable.zip"
$x86Zip    = Join-Path $RelDir "wmsstv-${Channel}-win32-desktop.zip"
$shaFile   = Join-Path $RelDir "SHA256SUMS.txt"
foreach ($f in @($cabAsset, $armZip, $x86Zip, $shaFile)) {
    if (-not (Test-Path $f)) { throw "Missing release artifact: $f. Run scripts\build_release.ps1 first." }
}
$shaBlock = (Get-Content -Raw $shaFile).Trim()

$body = @"
# WMSSTV $Channel pre-release

Retro all-mode amateur digital radio (full PocketDigi 1.0.12 legacy modes) & 10-mode pure fixed-point SSTV transceiver for **Windows Mobile 6.x / 5.0 (Pro & Standard), Windows CE 5.0 (`ARMV4I`)**, and **Win32 desktop (`x86`)** (GNU GPLv2).

> Rolling pre-release channel (Positron convention): fixed tag ``$Channel`` and fixed asset filenames, tracked by calendar build version ``YYYY.MM.DD.NN`` and exact source commit.

## Package Metadata
- **Channel / Tag**: ``$Channel``
- **Version**: ``$calVer``
- **Build Date**: ``$buildDate`` (UTC published: ``$utcNow``)
- **Source Commit**: ``$commit`` (``$shortSha``)
- **Configuration**: ``Release`` (Static ``/MT``, ``/SUBSYSTEM:WINDOWSCE,5.00``, zero static ``aygshell.lib`` / ``imaging.lib``, ``HI_RES_AWARE``)
- **Worktree at packaging time**: ``clean``

## Assets
- **``wmsstv-${Channel}-armv4i.cab``** — Standard Windows Mobile / WinCE 5.0–6.5 CAB installer (``WMSSTV.exe`` + 4 optional SEH-guarded DSP plugins: ``armv5te``, ``armv6``, ``vfpv2``, ``armv7`` + Start Menu shortcut). Installs to ``\Program Files\WMSSTV\``.
- **``wmsstv-${Channel}-wm-ce5-portable.zip``** — Zero-install portable archive for WM5/WM6/CE5 (extract anywhere; stores ``wmsstv.ini`` and ``SavedSSTV\`` next to ``WMSSTV.exe``).
- **``wmsstv-${Channel}-win32-desktop.zip``** — Win32 x86 desktop portable build (``WMSSTV.exe`` + ``wmsstv_dsp_x86_fp.dll``).
- **``SHA256SUMS.txt``** — SHA-256 verification manifest.

``````text
$shaBlock
``````

## Highlights & Real Hardware Verification
- **10 SSTV Modes (RX/TX)**: Martin M1/M2, Scottie S1/S2, Robot 36/72, PD50/90/120/180 with automatic VIS detection, flywheel line sync, and ±1.0% (±10,000 ppm) auto slant correction.
- **32 MB Slot-0 Safe**: ``>= 2 MiB`` image buffers route through WinCE ``0x42000000+`` shared memory (``large_alloc``); selectable TX Image Fit (Center Crop / Letterbox / Stretch; tap TX preview to cycle) + callsign overlay.
- **Bilingual UI (i18n)**: Built-in English & Simplified Chinese with auto system language detection and zero-recompile external ``.lang`` drop-in support.
- **Verified on Real Hardware**:
  - **TI AM3715** (ARMv7 Cortex-A8, WM6.5 WVGA ``480x800`` @ 192 DPI): ``wmsstv_dsp_armv7.dll`` **5.19x** demod speedup (Martin M1 RX 27.6x real-time, 3.6% CPU).
  - **Samsung S3C6410** (ARMv6Z ARM1176JZF-S + VFP11, WM6.1 WVGA ``800x480`` @ 192 DPI): ``wmsstv_dsp_armv6.dll`` **2.32x** demod speedup (Martin M1 RX 22.1x real-time, 4.5% CPU; verified over-the-air acoustic Robot 36 RX).
  - **WM5 Standard (Smartphone)** & **WM6 Pro Emulator**: keypad shortcuts, pure CE5 fallback (``CommandBar``), and built-in file picker without ``commdlg.dll``.
"@

$notesPath = Join-Path $RepoRoot "tmp\release-notes-${Channel}.md"
[IO.File]::WriteAllText($notesPath, $body, (New-Object Text.UTF8Encoding($false)))

if ($DryRun) {
    Write-Host "=== DRY RUN: Would publish '$Channel' at $commit ($calVer) ==="
    Get-Content $notesPath
    exit 0
}

# Recreate rolling nightly release if it already exists (refreshes GitHub publish date)
$prevEap = $ErrorActionPreference
$ErrorActionPreference = "Continue"
$existing = (& gh release view $Channel --json isImmutable 2>&1)
$viewRc = $LASTEXITCODE
$ErrorActionPreference = $prevEap
if ($viewRc -eq 0) {
    if (($existing -join "`n") -match '"isImmutable"\s*:\s*true') {
        throw "Existing release '$Channel' is marked immutable on GitHub; aborting."
    }
    Write-Host "Deleting existing rolling release '$Channel' to refresh publish date ..."
    gh release delete $Channel --yes --cleanup-tag
}

Write-Host "Aligning rolling tag '$Channel' to $commit ..."
git -C $RepoRoot tag -f $Channel $commit
git -C $RepoRoot push -f origin "refs/tags/$Channel"

Write-Host "Creating GitHub pre-release '$Channel' ($calVer) ..."
gh release create $Channel $cabAsset $armZip $x86Zip $shaFile `
    --prerelease `
    --title "WMSSTV $Channel ($calVer)" `
    --notes-file $notesPath

Write-Host "=== Published pre-release '$Channel' ($calVer) at $shortSha ==="
