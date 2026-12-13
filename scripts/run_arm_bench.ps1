param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",
    [int]$TimeoutSeconds = 300
)

$ErrorActionPreference = "Stop"

# RAPI 1 (rapi.dll) is 32-bit only; relaunch under SysWOW64 PowerShell if needed.
if ([IntPtr]::Size -ne 4) {
    $ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    if (-not (Test-Path $ps32)) { throw "32-bit PowerShell not found: $ps32" }
    & $ps32 -NoProfile -ExecutionPolicy Bypass -File $MyInvocation.MyCommand.Path `
        -Configuration $Configuration -TimeoutSeconds $TimeoutSeconds
    exit $LASTEXITCODE
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$LocalExe = Join-Path $RepoRoot "build\out\ARMV4I\$Configuration\arm_bench.exe"
if (-not (Test-Path $LocalExe)) {
    throw "arm_bench.exe not found at $LocalExe. Run scripts\build_wm_arm.ps1 first."
}

$rapiCode = @"
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class WmsstvRapi {
    [StructLayout(LayoutKind.Sequential)]
    public struct RAPIINIT {
        public int cbSize;
        public IntPtr heRapiInit;
        public int hrRapiInit;
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct CEOSVERSIONINFO {
        public uint dwOSVersionInfoSize;
        public uint dwMajorVersion;
        public uint dwMinorVersion;
        public uint dwBuildNumber;
        public uint dwPlatformId;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
        public string szCSDVersion;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct PROCESS_INFORMATION {
        public IntPtr hProcess;
        public IntPtr hThread;
        public uint dwProcessId;
        public uint dwThreadId;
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

function Copy-ToDevice([string]$localPath, [string]$remotePath) {
    $bytes = [IO.File]::ReadAllBytes($localPath)
    $h = [WmsstvRapi]::CeCreateFile($remotePath, [uint32]0x40000000, 0, [IntPtr]::Zero, 2, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvRapi]::INVALID_HANDLE) {
        throw "CeCreateFile($remotePath) failed err=$([WmsstvRapi]::CeGetLastError())"
    }
    try {
        $chunkSize = 16384
        $offset = 0
        while ($offset -lt $bytes.Length) {
            $len = [Math]::Min($chunkSize, $bytes.Length - $offset)
            $buf = New-Object byte[] $len
            [Array]::Copy($bytes, $offset, $buf, 0, $len)
            [uint32]$written = 0
            if (-not [WmsstvRapi]::CeWriteFile($h, $buf, [uint32]$len, [ref]$written, [IntPtr]::Zero) -or $written -ne $len) {
                throw "CeWriteFile failed at offset $offset err=$([WmsstvRapi]::CeGetLastError())"
            }
            $offset += $len
        }
    } finally {
        [void][WmsstvRapi]::CeCloseHandle($h)
    }
}

function Read-FromDevice([string]$remotePath) {
    $h = [WmsstvRapi]::CeCreateFile($remotePath, [uint32]2147483648, 3, [IntPtr]::Zero, 3, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvRapi]::INVALID_HANDLE) { return $null }
    $ms = New-Object IO.MemoryStream
    try {
        $buf = New-Object byte[] 16384
        while ($true) {
            [uint32]$got = 0
            if (-not [WmsstvRapi]::CeReadFile($h, $buf, [uint32]$buf.Length, [ref]$got, [IntPtr]::Zero)) { break }
            if ($got -eq 0) { break }
            $ms.Write($buf, 0, [int]$got)
        }
        return [Text.Encoding]::ASCII.GetString($ms.ToArray())
    } finally {
        [void][WmsstvRapi]::CeCloseHandle($h)
        $ms.Dispose()
    }
}

Write-Host "=== WMSSTV ARMV4I Emulator Benchmark Runner ==="
$ver = [WmsstvRapi]::Connect(30000)
Write-Host "Connected via RAPI 1: $ver"

$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$remoteDir = "\Temp\WMSSTV-bench-$stamp"
$remoteExe = "$remoteDir\arm_bench.exe"
$remoteLog = "$remoteDir\arm_bench.log"
$tmpDir = Join-Path $RepoRoot "tmp"
if (-not (Test-Path $tmpDir)) { New-Item -ItemType Directory -Path $tmpDir | Out-Null }
$localLog = Join-Path $tmpDir "arm_bench_result.log"

$exitCode = 1
try {
    [void][WmsstvRapi]::CeCreateDirectory("\Temp", [IntPtr]::Zero)
    if (-not [WmsstvRapi]::CeCreateDirectory($remoteDir, [IntPtr]::Zero)) {
        throw "CeCreateDirectory($remoteDir) failed err=$([WmsstvRapi]::CeGetLastError())"
    }
    Write-Host "Uploading $LocalExe -> $remoteExe ..."
    Copy-ToDevice $LocalExe $remoteExe
    $remotePlugins = @()
    foreach ($pname in @("wmsstv_dsp_armv5te.dll", "wmsstv_dsp_armv6.dll", "wmsstv_dsp_vfpv2.dll", "wmsstv_dsp_armv7.dll")) {
        $lp = Join-Path (Split-Path $LocalExe -Parent) $pname
        if (Test-Path $lp) {
            $rp = "$remoteDir\$pname"
            Write-Host "Uploading $pname ($((Get-Item $lp).Length) B) -> $rp ..."
            Copy-ToDevice $lp $rp
            $remotePlugins += $rp
        }
    }

    $pi = New-Object WmsstvRapi+PROCESS_INFORMATION
    if (-not [WmsstvRapi]::CeCreateProcess($remoteExe, "", [IntPtr]::Zero, [IntPtr]::Zero, $false, 0, [IntPtr]::Zero, $null, [IntPtr]::Zero, [ref]$pi)) {
        throw "CeCreateProcess($remoteExe) failed err=$([WmsstvRapi]::CeGetLastError())"
    }
    Write-Host "Launched arm_bench.exe (PID=$($pi.dwProcessId)); polling $remoteLog ..."
    if ($pi.hThread -ne [IntPtr]::Zero) { [void][WmsstvRapi]::CeCloseHandle($pi.hThread) }
    if ($pi.hProcess -ne [IntPtr]::Zero) { [void][WmsstvRapi]::CeCloseHandle($pi.hProcess) }

    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $printedLen = 0
    $done = $false
    $lastText = ""
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        $txt = Read-FromDevice $remoteLog
        if ($null -ne $txt -and $txt.Length -gt $printedLen) {
            Write-Host -NoNewline $txt.Substring($printedLen)
            $printedLen = $txt.Length
        }
        if ($null -ne $txt -and ($txt -match "ARM_BENCH_PASS" -or $txt -match "ARM_BENCH_FAIL")) {
            Start-Sleep -Seconds 1
            $txt2 = Read-FromDevice $remoteLog
            if ($null -ne $txt2 -and $txt2.Length -eq $txt.Length) {
                $lastText = $txt2
                $done = $true
                break
            }
        }
    }
    if (-not $done) { throw "Timed out after ${TimeoutSeconds}s waiting for ARM_BENCH_PASS/FAIL." }
    [IO.File]::WriteAllText($localLog, $lastText, [Text.Encoding]::ASCII)
    Write-Host "`nSaved log: $localLog"
    if ($lastText -match "ARM_BENCH_PASS") { $exitCode = 0 }
} finally {
    Start-Sleep -Milliseconds 500
    [void][WmsstvRapi]::CeDeleteFile($remoteLog)
    foreach ($rp in $remotePlugins) { [void][WmsstvRapi]::CeDeleteFile($rp) }
    [void][WmsstvRapi]::CeDeleteFile($remoteExe)
    [void][WmsstvRapi]::CeRemoveDirectory($remoteDir)
    [void][WmsstvRapi]::CeRapiUninit()
}
exit $exitCode
