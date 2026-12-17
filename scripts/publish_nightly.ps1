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
# WMSSTV $Channel pre-release (中 / EN)

复古全模式业余无线电数字通信（完整保留 PocketDigi 1.0.12 传统电传模式）与 10 模式纯定点 SSTV 慢扫描电视收发软件，面向 **Windows Mobile 6.x / 5.0（Professional & Standard）、Windows CE 5.0 (``ARMV4I``)** 以及 **Win32 桌面端 (``x86``)**（GNU GPLv2）。

Retro all-mode amateur digital radio (full PocketDigi 1.0.12 legacy modes) & 10-mode pure fixed-point SSTV transceiver for **Windows Mobile 6.x / 5.0 (Pro & Standard), Windows CE 5.0 (``ARMV4I``)**, and **Win32 desktop (``x86``)** (GNU GPLv2).

> 滚动预发布通道（沿用 Positron 方案）：固定 tag ``$Channel`` 与固定资产文件名，通过日历构建号 ``YYYY.MM.DD.NN`` 与精确源提交追踪版本。  
> Rolling pre-release channel (Positron convention): fixed tag ``$Channel`` and fixed asset filenames, tracked by calendar build version ``YYYY.MM.DD.NN`` and exact source commit.

## 构建元数据 / Package Metadata
- **Channel / Tag**: ``$Channel``
- **Version / 版本号**: ``$calVer``
- **Build Date / 构建日期**: ``$buildDate`` (UTC published: ``$utcNow``)
- **Source Commit / 源提交**: ``$commit`` (``$shortSha``)
- **Configuration / 构建配置**: ``Release`` (静态 ``/MT``, ``/SUBSYSTEM:WINDOWSCE,5.00``, 零静态 ``aygshell.lib`` / ``imaging.lib``, ``HI_RES_AWARE``)
- **Worktree / 工作区状态**: ``clean``

## 发布资产与校验 / Assets & SHA-256
- **``wmsstv-${Channel}-armv4i.cab``** — 标准 WM5/WM6/CE5 CAB 安装包（含主程序 + 4 枚 SEH 探测可选加速插件 ``armv5te`` / ``armv6`` / ``vfpv2`` / ``armv7`` + 开始菜单快捷方式，安装至 ``\Program Files\WMSSTV\``）。  
  Standard Windows Mobile / WinCE 5.0–6.5 CAB installer (``WMSSTV.exe`` + 4 optional SEH-guarded DSP plugins + Start Menu shortcut; installs to ``\Program Files\WMSSTV\``).
- **``wmsstv-${Channel}-wm-ce5-portable.zip``** — WM5/WM6/CE5 绿色免安装包（解压即用，配置 ``wmsstv.ini`` 与收图 ``SavedSSTV\`` 保存在同目录）。  
  Zero-install portable archive for WM5/WM6/CE5 (extract anywhere; keeps ``wmsstv.ini`` and ``SavedSSTV\`` next to ``WMSSTV.exe``).
- **``wmsstv-${Channel}-win32-desktop.zip``** — Win32 x86 桌面绿色版（含 ``WMSSTV.exe`` 与 ``wmsstv_dsp_x86_fp.dll``）。  
  Win32 x86 desktop portable build (``WMSSTV.exe`` + ``wmsstv_dsp_x86_fp.dll``).
- **``SHA256SUMS.txt``** — SHA-256 校验清单 / SHA-256 verification manifest.

``````text
$shaBlock
``````

## 核心亮点与真机实测 / Highlights & Real Hardware Verification
- **10 种主流 SSTV 模式收发 / 10 SSTV Modes (RX/TX)**：支持 Martin M1/M2、Scottie S1/S2、Robot 36/72、PD50/90/120/180，内置自动 VIS 识别、抗噪飞轮行同步与 ±1.0%（±10,000 ppm）自动斜率校正。  
  Martin M1/M2, Scottie S1/S2, Robot 36/72, PD50/90/120/180 with automatic VIS detection, flywheel line sync, and ±1.0% (±10,000 ppm) auto slant correction.
- **32 MB Slot-0 内存安全与发射图管线 / 32 MB Slot-0 Safe & TX Pipeline**：``>= 2 MiB`` 图像缓冲经 WinCE ``0x42000000+`` 共享大内存区分配（``large_alloc``）；支持三种发射图缩放模式（居中裁剪 / 黑边适配 / 拉伸铺满，轻点发射预览图即可循环切换）与呼号水印。  
  ``>= 2 MiB`` image buffers route through WinCE ``0x42000000+`` shared memory (``large_alloc``); selectable TX Image Fit (Center Crop / Letterbox / Stretch; tap TX preview to cycle) + callsign overlay.
- **中英双语与外部扩展 / Bilingual UI (i18n)**：内置简体中文与英文，默认自动跟随系统语言，支持同目录 ``lang\`` 零重编译新增语言包。  
  Built-in Simplified Chinese & English with automatic OS language detection and zero-recompile external ``lang\`` drop-in support.
- **多机实测验收 / Verified on Real Hardware**：
  - **Unitech PA692 — TI AM3715**（ARMv7 Cortex-A8, 中文 WM6.5 WVGA ``480x800`` @ 192 DPI）：``wmsstv_dsp_armv7.dll`` 解调提速 **5.19×**（Martin M1 RX 27.6× 实时，CPU 3.6%）。
  - **华为 EC T820 (Huawei EC T820) — Samsung S3C6410**（ARMv6Z ARM1176JZF-S + VFP11, 中文 WM6.1 横屏 WVGA ``800x480`` @ 192 DPI）：``wmsstv_dsp_armv6.dll`` 解调提速 **2.32×**（Martin M1 RX 22.1× 实时，CPU 4.5%；完成真实麦克风空口 Robot 36 接收验证）。
  - **Opticon H-21 — Qualcomm MSM7225**（ARMv6 ARM1136EJ-S @ 528 MHz, 无 VFP, 英文 WM6.5 VGA ``480x640`` @ 192 DPI）：SEH 零崩溃安全拦截 VFPv2 与 ARMv7，``wmsstv_dsp_armv6.dll`` 解调提速 **2.32×** / FFT 提速 **2.05×**（Martin M1 RX 17.8× 实时，CPU 5.6%）。
  - **华为 C8300 (Huawei C8300) — 海思 K3 / Hi3611**（ARMv5TEJ ARM926EJ-S, 无 VFP, 中文 WM6.5.3 HVGA ``320x480``）：SEH 零崩溃三连拦截 VFPv2 / ARMv7 / ARMv6，自动命中汇编插件 ``wmsstv_dsp_armv5te.dll`` 解调提速 **1.87×** / FFT 提速 **1.68×**（PD120 RX 13.1× 实时，CPU 7.6%）。
  - **WM5 Standard (Smartphone)** 与 **WM6 Pro 模拟器**：通过物理数字键快捷操作、纯 CE5 ``CommandBar`` 降级与无 ``commdlg.dll`` 内置选图器验收。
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
