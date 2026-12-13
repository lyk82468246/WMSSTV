param(
    [string]$Channel = "nightly",
    [int]$TimeoutSeconds = 120
)

$ErrorActionPreference = "Stop"

if ([IntPtr]::Size -ne 4) {
    $ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    & $ps32 -NoProfile -ExecutionPolicy Bypass -File $MyInvocation.MyCommand.Path `
        -Channel $Channel -TimeoutSeconds $TimeoutSeconds
    exit $LASTEXITCODE
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$CabPath  = Join-Path $RepoRoot "build\release\wmsstv-${Channel}-armv4i.cab"
if (-not (Test-Path $CabPath)) { throw "CAB not found: $CabPath. Run scripts\build_release.ps1 first." }

$rapiCode = @"
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class WmsstvCabRapi {
    [StructLayout(LayoutKind.Sequential)] public struct RAPIINIT { public int cbSize; public IntPtr heRapiInit; public int hrRapiInit; }
    [StructLayout(LayoutKind.Sequential)] public struct PROCESS_INFORMATION { public IntPtr hProcess; public IntPtr hThread; public uint dwProcessId; public uint dwThreadId; }
    [DllImport("rapi.dll")] public static extern int CeRapiInitEx(ref RAPIINIT pRapiInit);
    [DllImport("rapi.dll")] public static extern int CeRapiUninit();
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeCreateDirectory(string path, IntPtr sa);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeRemoveDirectory(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeDeleteFile(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern uint CeGetFileAttributes(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern uint CeGetSpecialFolderPath(int nFolder, uint nBufLen, System.Text.StringBuilder lpBuf);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern IntPtr CeCreateFile(string name, uint access, uint share, IntPtr sa, uint disp, uint flags, IntPtr tmpl);
    [DllImport("rapi.dll")] public static extern bool CeWriteFile(IntPtr h, byte[] buf, uint len, out uint written, IntPtr ovl);
    [DllImport("rapi.dll")] public static extern bool CeReadFile(IntPtr h, byte[] buf, uint len, out uint read, IntPtr ovl);
    [DllImport("rapi.dll")] public static extern bool CeCloseHandle(IntPtr h);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeCreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, IntPtr si, out PROCESS_INFORMATION pi);
    [DllImport("rapi.dll")] public static extern uint CeGetLastError();
    [DllImport("kernel32.dll")] public static extern uint WaitForSingleObject(IntPtr h, uint ms);
    public static readonly IntPtr INVALID_HANDLE = new IntPtr(-1);
    public static void Connect(uint timeoutMs) {
        RAPIINIT ri = new RAPIINIT(); ri.cbSize = Marshal.SizeOf(typeof(RAPIINIT)); ri.heRapiInit = IntPtr.Zero;
        int hr = CeRapiInitEx(ref ri); if (hr != 0) throw new Exception("CeRapiInitEx hr=0x" + hr.ToString("X8"));
        if (WaitForSingleObject(ri.heRapiInit, timeoutMs) != 0 || ri.hrRapiInit != 0) { CeRapiUninit(); throw new Exception("RAPI connect failed"); }
    }
}
"@
Add-Type -TypeDefinition $rapiCode

function Push-Dev([string]$l, [string]$r) {
    $b = [IO.File]::ReadAllBytes($l)
    $h = [WmsstvCabRapi]::CeCreateFile($r, [uint32]0x40000000, 0, [IntPtr]::Zero, 2, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvCabRapi]::INVALID_HANDLE) { throw "CreateFile($r) err=$([WmsstvCabRapi]::CeGetLastError())" }
    try {
        for ($off = 0; $off -lt $b.Length; $off += 16384) {
            $len = [Math]::Min(16384, $b.Length - $off)
            $buf = New-Object byte[] $len; [Array]::Copy($b, $off, $buf, 0, $len)
            [uint32]$wr = 0
            if (-not [WmsstvCabRapi]::CeWriteFile($h, $buf, [uint32]$len, [ref]$wr, [IntPtr]::Zero) -or $wr -ne $len) { throw "WriteFile($r) failed" }
        }
    } finally { [void][WmsstvCabRapi]::CeCloseHandle($h) }
}
function Pull-Dev([string]$r) {
    $h = [WmsstvCabRapi]::CeCreateFile($r, [uint32]2147483648, 3, [IntPtr]::Zero, 3, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvCabRapi]::INVALID_HANDLE) { return $null }
    $ms = New-Object IO.MemoryStream
    try {
        $buf = New-Object byte[] 16384
        while ($true) {
            [uint32]$g = 0
            if (-not [WmsstvCabRapi]::CeReadFile($h, $buf, [uint32]$buf.Length, [ref]$g, [IntPtr]::Zero) -or $g -eq 0) { break }
            $ms.Write($buf, 0, [int]$g)
        }
        return $ms.ToArray()
    } finally { [void][WmsstvCabRapi]::CeCloseHandle($h); $ms.Dispose() }
}
function Test-DevExists([string]$r) {
    return ([WmsstvCabRapi]::CeGetFileAttributes($r) -ne [uint32]::MaxValue)
}

Write-Host "=== WMSSTV WM6 CAB Installation & Smoke Test ==="
[WmsstvCabRapi]::Connect(30000)

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$rDir  = "\Temp\WMSSTV-cab-$stamp"
$rCab  = "$rDir\wmsstv-${Channel}-armv4i.cab"
$rWav  = "$rDir\cab_tx.wav"
$rLog  = "$rDir\cab_tx.log"
$sbProg = New-Object System.Text.StringBuilder 260
$progLen = [WmsstvCabRapi]::CeGetSpecialFolderPath(0x0002, 260, $sbProg)
if ($progLen -eq 0) {
    $progLen = [WmsstvCabRapi]::CeGetSpecialFolderPath(0x000B, 260, $sbProg) # Smartphone Start Menu
}
$progDir = if ($progLen -gt 0) { $sbProg.ToString().TrimEnd('\') } else { "\Windows\Start Menu\Programs" }
$expected = @(
    "\Program Files\WMSSTV\WMSSTV.exe",
    "\Program Files\WMSSTV\wmsstv_dsp_armv5te.dll",
    "\Program Files\WMSSTV\wmsstv_dsp_armv6.dll",
    "\Program Files\WMSSTV\wmsstv_dsp_vfpv2.dll",
    "\Program Files\WMSSTV\wmsstv_dsp_armv7.dll",
    "\Program Files\WMSSTV\LICENSE.txt",
    "\Program Files\WMSSTV\THIRD_PARTY_NOTICES.txt",
    "$progDir\WMSSTV.lnk"
)

try {
    [void][WmsstvCabRapi]::CeCreateDirectory("\Temp", [IntPtr]::Zero)
    if (-not [WmsstvCabRapi]::CeCreateDirectory($rDir, [IntPtr]::Zero)) { throw "CeCreateDirectory($rDir) failed" }

    # Pre-seed user data (wmsstv.ini + SavedSSTV\keep.txt) to verify CAB upgrade preserves user files!
    # Back up any real user wmsstv.ini first; clean up sentinel afterwards so device keeps Language=auto!
    [void][WmsstvCabRapi]::CeCreateDirectory("\Program Files\WMSSTV", [IntPtr]::Zero)
    [void][WmsstvCabRapi]::CeCreateDirectory("\Program Files\WMSSTV\SavedSSTV", [IntPtr]::Zero)
    $prevIniBytes = Pull-Dev "\Program Files\WMSSTV\wmsstv.ini"
    $hadRealIni = ($null -ne $prevIniBytes -and $prevIniBytes.Length -gt 0 -and ([Text.Encoding]::ASCII.GetString($prevIniBytes) -notmatch "BG7KEEP"))
    $sentinelIni  = Join-Path $RepoRoot "tmp\cab_sentinel.ini"
    $sentinelKeep = Join-Path $RepoRoot "tmp\cab_sentinel_keep.txt"
    [IO.File]::WriteAllText($sentinelIni, "[General]`r`nLanguage=auto`r`n[SSTV]`r`nCallsign=BG7KEEP`r`n")
    [IO.File]::WriteAllText($sentinelKeep, "USER_SAVED_SSTV_OK")
    Push-Dev $sentinelIni  "\Program Files\WMSSTV\wmsstv.ini"
    Push-Dev $sentinelKeep "\Program Files\WMSSTV\SavedSSTV\keep.txt"
    Remove-Item -Force $sentinelIni, $sentinelKeep -ErrorAction SilentlyContinue

    Write-Host "Uploading $CabPath ($((Get-Item $CabPath).Length) B) -> $rCab ..."
    Push-Dev $CabPath $rCab

    $pi = New-Object WmsstvCabRapi+PROCESS_INFORMATION
    $wceArgs = "/silent /noui `"$rCab`""
    Write-Host "Launching \Windows\wceload.exe $wceArgs ..."
    if (-not [WmsstvCabRapi]::CeCreateProcess("\Windows\wceload.exe", $wceArgs, [IntPtr]::Zero, [IntPtr]::Zero, $false, 0, [IntPtr]::Zero, $null, [IntPtr]::Zero, [ref]$pi)) {
        throw "CeCreateProcess(wceload.exe) failed err=$([WmsstvCabRapi]::CeGetLastError())"
    }
    if ($pi.hThread -ne [IntPtr]::Zero)  { [void][WmsstvCabRapi]::CeCloseHandle($pi.hThread) }
    if ($pi.hProcess -ne [IntPtr]::Zero) { [void][WmsstvCabRapi]::CeCloseHandle($pi.hProcess) }

    # When upgrading over an existing install, all 7 paths may already exist before
    # wceload.exe finishes uninstalling old files and extracting new ones. Give
    # wceload.exe a short settle window, then retry CeCreateProcess if momentarily absent.
    Start-Sleep -Seconds 6
    $dl = (Get-Date).AddSeconds($TimeoutSeconds)
    $allFound = $false
    while ((Get-Date) -lt $dl) {
        Start-Sleep -Seconds 2
        $missing = @($expected | Where-Object { -not (Test-DevExists $_) })
        if ($missing.Count -eq 0) { $allFound = $true; break }
    }
    if (-not $allFound) {
        $missing = @($expected | Where-Object { -not (Test-DevExists $_) })
        throw ("CAB install timed out; missing: " + ($missing -join ", "))
    }
    Write-Host "[PASS] All $($expected.Count) CAB files & Start Menu shortcut verified on device:"
    foreach ($p in $expected) { Write-Host "  OK: $p" }

    # Verify CAB install/upgrade preserved pre-existing wmsstv.ini & SavedSSTV\keep.txt
    $iniAfter = Pull-Dev "\Program Files\WMSSTV\wmsstv.ini"
    $keepAfter = Pull-Dev "\Program Files\WMSSTV\SavedSSTV\keep.txt"
    if ($null -eq $iniAfter -or ([Text.Encoding]::ASCII.GetString($iniAfter) -notmatch "BG7KEEP")) {
        throw "CAB upgrade wiped or altered user wmsstv.ini!"
    }
    if ($null -eq $keepAfter -or ([Text.Encoding]::ASCII.GetString($keepAfter) -notmatch "USER_SAVED_SSTV_OK")) {
        throw "CAB upgrade wiped or altered SavedSSTV\keep.txt!"
    }
    Write-Host "[PASS] CAB upgrade preserved existing wmsstv.ini and SavedSSTV\ user data."
    [void][WmsstvCabRapi]::CeDeleteFile("\Program Files\WMSSTV\SavedSSTV\keep.txt")
    if ($hadRealIni) {
        $restIni = Join-Path $RepoRoot "tmp\cab_restore.ini"
        [IO.File]::WriteAllBytes($restIni, $prevIniBytes)
        Push-Dev $restIni "\Program Files\WMSSTV\wmsstv.ini"
        Remove-Item -Force $restIni -ErrorAction SilentlyContinue
    } else {
        [void][WmsstvCabRapi]::CeDeleteFile("\Program Files\WMSSTV\wmsstv.ini")
    }

    # Run installed EXE from \Program Files\WMSSTV\WMSSTV.exe
    Start-Sleep -Seconds 1
    $pi2 = New-Object WmsstvCabRapi+PROCESS_INFORMATION
    $smokeArgs = "--smoke-tx-card BG7CAB robot36 `"$rWav`" `"$rLog`""
    Write-Host "`nRunning installed \Program Files\WMSSTV\WMSSTV.exe $smokeArgs ..."
    if (-not [WmsstvCabRapi]::CeCreateProcess("\Program Files\WMSSTV\WMSSTV.exe", $smokeArgs, [IntPtr]::Zero, [IntPtr]::Zero, $false, 0, [IntPtr]::Zero, $null, [IntPtr]::Zero, [ref]$pi2)) {
        throw "CeCreateProcess(installed WMSSTV.exe) failed err=$([WmsstvCabRapi]::CeGetLastError())"
    }
    if ($pi2.hThread -ne [IntPtr]::Zero)  { [void][WmsstvCabRapi]::CeCloseHandle($pi2.hThread) }
    if ($pi2.hProcess -ne [IntPtr]::Zero) { [void][WmsstvCabRapi]::CeCloseHandle($pi2.hProcess) }

    $logTxt = ""
    $dl2 = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $dl2) {
        Start-Sleep -Seconds 1
        $b1 = Pull-Dev $rLog
        if ($null -ne $b1 -and $b1.Length -gt 0) {
            $t1 = [Text.Encoding]::ASCII.GetString($b1)
            if ($t1 -match "SMOKE_PASS" -or $t1 -match "SMOKE_FAIL") { $logTxt = $t1; break }
        }
    }
    Write-Host $logTxt
    if ($logTxt -notmatch "SMOKE_PASS") { throw "Installed WMSSTV.exe smoke check failed" }
    Write-Host "=== WM6 CAB INSTALL & INSTALLED SMOKE PASSED ==="
} finally {
    Start-Sleep -Milliseconds 600
    foreach ($f in @($rLog, $rWav, $rCab)) { [void][WmsstvCabRapi]::CeDeleteFile($f) }
    [void][WmsstvCabRapi]::CeRemoveDirectory($rDir)
    [void][WmsstvCabRapi]::CeRapiUninit()
}
exit 0
