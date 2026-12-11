param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",
    [string]$Callsign = "BG7TEST",
    [string]$TxMode = "robot36",
    [int]$TimeoutSeconds = 180
)

$ErrorActionPreference = "Stop"

# RAPI 1 (rapi.dll) is 32-bit only; relaunch under SysWOW64 PowerShell if needed.
if ([IntPtr]::Size -ne 4) {
    $ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    if (-not (Test-Path $ps32)) { throw "32-bit PowerShell not found: $ps32" }
    & $ps32 -NoProfile -ExecutionPolicy Bypass -File $MyInvocation.MyCommand.Path `
        -Configuration $Configuration -Callsign $Callsign -TxMode $TxMode -TimeoutSeconds $TimeoutSeconds
    exit $LASTEXITCODE
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$LocalExe = Join-Path $RepoRoot "build\out\ARMV4I\$Configuration\WMSSTV.exe"
$LocalWav = Join-Path $RepoRoot "tmp\sstv_samples\robot36.wav"
if (-not (Test-Path $LocalExe)) { throw "WMSSTV.exe not found at $LocalExe" }
if (-not (Test-Path $LocalWav)) {
    throw "Sample WAV not found at $LocalWav. Run sstv_bench.exe --export-samples tmp\sstv_samples first."
}

$rapiCode = @"
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class WmsstvSmokeRapi {
    [StructLayout(LayoutKind.Sequential)]
    public struct RAPIINIT { public int cbSize; public IntPtr heRapiInit; public int hrRapiInit; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct CEOSVERSIONINFO {
        public uint dwOSVersionInfoSize; public uint dwMajorVersion; public uint dwMinorVersion;
        public uint dwBuildNumber; public uint dwPlatformId;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string szCSDVersion;
    }
    [StructLayout(LayoutKind.Sequential)]
    public struct PROCESS_INFORMATION {
        public IntPtr hProcess; public IntPtr hThread; public uint dwProcessId; public uint dwThreadId;
    }
    [DllImport("rapi.dll")] public static extern int CeRapiInitEx(ref RAPIINIT pRapiInit);
    [DllImport("rapi.dll")] public static extern int CeRapiUninit();
    [DllImport("rapi.dll")] public static extern bool CeGetVersionEx(ref CEOSVERSIONINFO ver);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeCreateDirectory(string path, IntPtr sa);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeRemoveDirectory(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeDeleteFile(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr CeCreateFile(string name, uint access, uint share, IntPtr sa, uint disp, uint flags, IntPtr tmpl);
    [DllImport("rapi.dll")] public static extern bool CeWriteFile(IntPtr h, byte[] buf, uint len, out uint written, IntPtr ovl);
    [DllImport("rapi.dll")] public static extern bool CeReadFile(IntPtr h, byte[] buf, uint len, out uint read, IntPtr ovl);
    [DllImport("rapi.dll")] public static extern bool CeCloseHandle(IntPtr h);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)]
    public static extern bool CeCreateProcess(string app, string cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, IntPtr env, string cwd, IntPtr si, out PROCESS_INFORMATION pi);
    [DllImport("rapi.dll")] public static extern uint CeGetLastError();
    [DllImport("kernel32.dll")] public static extern uint WaitForSingleObject(IntPtr h, uint ms);
    public static readonly IntPtr INVALID_HANDLE = new IntPtr(-1);

    public static string Connect(uint timeoutMs) {
        RAPIINIT ri = new RAPIINIT();
        ri.cbSize = Marshal.SizeOf(typeof(RAPIINIT));
        ri.heRapiInit = IntPtr.Zero;
        int hr = CeRapiInitEx(ref ri);
        if (hr != 0) throw new Exception("CeRapiInitEx failed hr=0x" + hr.ToString("X8"));
        uint w = WaitForSingleObject(ri.heRapiInit, timeoutMs);
        if (w != 0) { CeRapiUninit(); throw new Exception("RAPI connect timeout wait=" + w); }
        if (ri.hrRapiInit != 0) { CeRapiUninit(); throw new Exception("RAPI init hr=0x" + ri.hrRapiInit.ToString("X8")); }
        CEOSVERSIONINFO v = new CEOSVERSIONINFO();
        v.dwOSVersionInfoSize = (uint)Marshal.SizeOf(typeof(CEOSVERSIONINFO));
        if (!CeGetVersionEx(ref v)) return "CE (version unknown)";
        return string.Format("CE {0}.{1}.{2}", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    }
}
"@
Add-Type -TypeDefinition $rapiCode

function Push-ToDevice([string]$localPath, [string]$remotePath) {
    $bytes = [IO.File]::ReadAllBytes($localPath)
    $h = [WmsstvSmokeRapi]::CeCreateFile($remotePath, [uint32]0x40000000, 0, [IntPtr]::Zero, 2, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvSmokeRapi]::INVALID_HANDLE) { throw "CeCreateFile($remotePath) err=$([WmsstvSmokeRapi]::CeGetLastError())" }
    try {
        $off = 0
        while ($off -lt $bytes.Length) {
            $len = [Math]::Min(16384, $bytes.Length - $off)
            $buf = New-Object byte[] $len
            [Array]::Copy($bytes, $off, $buf, 0, $len)
            [uint32]$wr = 0
            if (-not [WmsstvSmokeRapi]::CeWriteFile($h, $buf, [uint32]$len, [ref]$wr, [IntPtr]::Zero) -or $wr -ne $len) {
                throw "CeWriteFile($remotePath) failed at $off err=$([WmsstvSmokeRapi]::CeGetLastError())"
            }
            $off += $len
        }
    } finally { [void][WmsstvSmokeRapi]::CeCloseHandle($h) }
}

function Pull-BytesFromDevice([string]$remotePath) {
    $h = [WmsstvSmokeRapi]::CeCreateFile($remotePath, [uint32]2147483648, 3, [IntPtr]::Zero, 3, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvSmokeRapi]::INVALID_HANDLE) { return $null }
    $ms = New-Object IO.MemoryStream
    try {
        $buf = New-Object byte[] 16384
        while ($true) {
            [uint32]$got = 0
            if (-not [WmsstvSmokeRapi]::CeReadFile($h, $buf, [uint32]$buf.Length, [ref]$got, [IntPtr]::Zero)) { break }
            if ($got -eq 0) { break }
            $ms.Write($buf, 0, [int]$got)
        }
        return $ms.ToArray()
    } finally { [void][WmsstvSmokeRapi]::CeCloseHandle($h); $ms.Dispose() }
}

function Run-RemoteSmoke([string]$exePath, [string]$cmdArgs, [string]$remoteLog, [int]$timeoutSec) {
    $pi = New-Object WmsstvSmokeRapi+PROCESS_INFORMATION
    if (-not [WmsstvSmokeRapi]::CeCreateProcess($exePath, $cmdArgs, [IntPtr]::Zero, [IntPtr]::Zero, $false, 0, [IntPtr]::Zero, $null, [IntPtr]::Zero, [ref]$pi)) {
        throw "CeCreateProcess($exePath $cmdArgs) failed err=$([WmsstvSmokeRapi]::CeGetLastError())"
    }
    if ($pi.hThread -ne [IntPtr]::Zero)  { [void][WmsstvSmokeRapi]::CeCloseHandle($pi.hThread) }
    if ($pi.hProcess -ne [IntPtr]::Zero) { [void][WmsstvSmokeRapi]::CeCloseHandle($pi.hProcess) }
    $deadline = (Get-Date).AddSeconds($timeoutSec)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 1
        $b1 = Pull-BytesFromDevice $remoteLog
        if ($null -ne $b1 -and $b1.Length -gt 0) {
            $t1 = [Text.Encoding]::ASCII.GetString($b1)
            if ($t1 -match "SMOKE_PASS" -or $t1 -match "SMOKE_FAIL") {
                Start-Sleep -Milliseconds 600
                $b2 = Pull-BytesFromDevice $remoteLog
                if ($null -ne $b2 -and $b2.Length -eq $b1.Length) { return $t1 }
            }
        }
    }
    throw "Timed out waiting for $remoteLog"
}

Write-Host "=== WMSSTV WM6 ARMV4I End-to-End Smoke Runner ==="
$ver = [WmsstvSmokeRapi]::Connect(30000)
Write-Host "Connected via RAPI 1: $ver"

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$rDir = "\Temp\WMSSTV-smoke-$stamp"
$rExe = "$rDir\WMSSTV.exe"
$rInWav = "$rDir\robot36.wav"
$rOutPng = "$rDir\decoded.png"
$rDecLog = "$rDir\decode.log"
$rTxWav = "$rDir\tx_card.wav"
$rTxLog = "$rDir\tx.log"

$outDir = Join-Path $RepoRoot "tmp\wm_smoke"
if (-not (Test-Path $outDir)) { New-Item -ItemType Directory -Path $outDir | Out-Null }

$ok = $false
try {
    [void][WmsstvSmokeRapi]::CeCreateDirectory("\Temp", [IntPtr]::Zero)
    if (-not [WmsstvSmokeRapi]::CeCreateDirectory($rDir, [IntPtr]::Zero)) {
        throw "CeCreateDirectory($rDir) failed err=$([WmsstvSmokeRapi]::CeGetLastError())"
    }
    Write-Host "Uploading WMSSTV.exe ($((Get-Item $LocalExe).Length) B) and robot36.wav ..."
    Push-ToDevice $LocalExe $rExe
    Push-ToDevice $LocalWav $rInWav

    Write-Host "`n[1/2] Running WMSSTV.exe --smoke-decode on emulator ..."
    $decLog = Run-RemoteSmoke $rExe "--smoke-decode `"$rInWav`" `"$rOutPng`" `"$rDecLog`"" $rDecLog $TimeoutSeconds
    Write-Host $decLog
    [IO.File]::WriteAllText((Join-Path $outDir "decode.log"), $decLog, [Text.Encoding]::ASCII)

    $pngBytes = Pull-BytesFromDevice $rOutPng
    if ($null -eq $pngBytes -or $pngBytes.Length -lt 32) { throw "Failed to pull decoded.png from device" }
    $localPng = Join-Path $outDir "decoded.png"
    [IO.File]::WriteAllBytes($localPng, $pngBytes)
    $pngSig = ($pngBytes[0] -eq 0x89 -and $pngBytes[1] -eq 0x50 -and $pngBytes[2] -eq 0x4E -and $pngBytes[3] -eq 0x47)
    $pngW = ([int]$pngBytes[16] -shl 24) -bor ([int]$pngBytes[17] -shl 16) -bor ([int]$pngBytes[18] -shl 8) -bor [int]$pngBytes[19]
    $pngH = ([int]$pngBytes[20] -shl 24) -bor ([int]$pngBytes[21] -shl 16) -bor ([int]$pngBytes[22] -shl 8) -bor [int]$pngBytes[23]
    Write-Host "Pulled decoded.png: $($pngBytes.Length) bytes, PNG_SIG=$pngSig, IHDR=${pngW}x${pngH}"

    Write-Host "`n[2/2] Running WMSSTV.exe --smoke-tx-card on emulator ..."
    $txLog = Run-RemoteSmoke $rExe "--smoke-tx-card `"$Callsign`" `"$TxMode`" `"$rTxWav`" `"$rTxLog`"" $rTxLog $TimeoutSeconds
    Write-Host $txLog
    [IO.File]::WriteAllText((Join-Path $outDir "tx.log"), $txLog, [Text.Encoding]::ASCII)

    $wavBytes = Pull-BytesFromDevice $rTxWav
    if ($null -eq $wavBytes -or $wavBytes.Length -lt 44000) { throw "Failed to pull tx_card.wav from device" }
    $localTxWav = Join-Path $outDir "tx_card.wav"
    [IO.File]::WriteAllBytes($localTxWav, $wavBytes)
    $wavSig = ([Text.Encoding]::ASCII.GetString($wavBytes, 0, 4) -eq "RIFF" -and [Text.Encoding]::ASCII.GetString($wavBytes, 8, 4) -eq "WAVE")
    Write-Host "Pulled tx_card.wav: $($wavBytes.Length) bytes, RIFF_WAVE=$wavSig"

    if (($decLog -match "SMOKE_PASS") -and ($txLog -match "SMOKE_PASS") -and $pngSig -and $pngW -eq 320 -and $pngH -eq 240 -and $wavSig) {
        Write-Host "`n=== WM6 EMULATOR END-TO-END SMOKE PASSED ==="
        $ok = $true
    }
} finally {
    Start-Sleep -Milliseconds 600
    foreach ($f in @($rDecLog, $rOutPng, $rTxLog, $rTxWav, $rInWav, $rExe)) { [void][WmsstvSmokeRapi]::CeDeleteFile($f) }
    [void][WmsstvSmokeRapi]::CeRemoveDirectory($rDir)
    [void][WmsstvSmokeRapi]::CeRapiUninit()
}
if (-not $ok) { exit 1 }
exit 0
