param(
    [ValidateSet("Release", "Debug")]
    [string]$Configuration = "Release",
    [int]$TimeoutSeconds = 120
)

$ErrorActionPreference = "Stop"

if ([IntPtr]::Size -ne 4) {
    $ps32 = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    & $ps32 -NoProfile -ExecutionPolicy Bypass -File $MyInvocation.MyCommand.Path `
        -Configuration $Configuration -TimeoutSeconds $TimeoutSeconds
    exit $LASTEXITCODE
}

Add-Type -AssemblyName System.Drawing
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Win32Exe = Join-Path $RepoRoot "build\out\Win32\$Configuration\WMSSTV.exe"
$ArmExe   = Join-Path $RepoRoot "build\out\ARMV4I\$Configuration\WMSSTV.exe"
$SampleWav = Join-Path $RepoRoot "tmp\sstv_samples\robot36.wav"
if (-not (Test-Path $Win32Exe))  { throw "Missing $Win32Exe" }
if (-not (Test-Path $ArmExe))    { throw "Missing $ArmExe" }
if (-not (Test-Path $SampleWav)) { throw "Missing $SampleWav" }

function Test-CapturedPng([string]$pngPath, [int]$expectW, [int]$expectH) {
    if (-not (Test-Path $pngPath)) { throw "Missing PNG: $pngPath" }
    $bmp = New-Object System.Drawing.Bitmap($pngPath)
    try {
        $w = $bmp.Width; $h = $bmp.Height
        if ($expectW -gt 0 -and ($w -ne $expectW -or $h -ne $expectH)) {
            throw "PNG $pngPath expected ${expectW}x${expectH}, got ${w}x${h}"
        }
        $nonBlack = 0; $nonWhite = 0; $colorful = 0; $sampled = 0
        $stepX = [Math]::Max(1, [int]($w / 48))
        $stepY = [Math]::Max(1, [int]($h / 48))
        for ($y = 0; $y -lt $h; $y += $stepY) {
            for ($x = 0; $x -lt $w; $x += $stepX) {
                $c = $bmp.GetPixel($x, $y)
                $sampled++
                if ($c.R -gt 12 -or $c.G -gt 12 -or $c.B -gt 12) { $nonBlack++ }
                if ($c.R -lt 245 -or $c.G -lt 245 -or $c.B -lt 245) { $nonWhite++ }
                $mx = [Math]::Max($c.R, [Math]::Max($c.G, $c.B))
                $mn = [Math]::Min($c.R, [Math]::Min($c.G, $c.B))
                if (($mx - $mn) -gt 25) { $colorful++ }
            }
        }
        Write-Host ("  [IMG PASS] {0}: {1}x{2} ({3} B), nonBlack={4}/{6}, colorful={5}/{6}" -f `
            (Split-Path $pngPath -Leaf), $w, $h, (Get-Item $pngPath).Length, $nonBlack, $colorful, $sampled)
        if ($nonBlack -lt ($sampled / 4) -or $nonWhite -lt ($sampled / 4) -or $colorful -lt 20) {
            throw "PNG $pngPath failed pixel richness check (nonBlack=$nonBlack, nonWhite=$nonWhite, colorful=$colorful)"
        }
    } finally { $bmp.Dispose() }
}

$rapiCode = @"
using System;
using System.IO;
using System.Runtime.InteropServices;

public static class WmsstvGuiRapi {
    [StructLayout(LayoutKind.Sequential)] public struct RAPIINIT { public int cbSize; public IntPtr heRapiInit; public int hrRapiInit; }
    [StructLayout(LayoutKind.Sequential)] public struct PROCESS_INFORMATION { public IntPtr hProcess; public IntPtr hThread; public uint dwProcessId; public uint dwThreadId; }
    [DllImport("rapi.dll")] public static extern int CeRapiInitEx(ref RAPIINIT pRapiInit);
    [DllImport("rapi.dll")] public static extern int CeRapiUninit();
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeCreateDirectory(string path, IntPtr sa);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeRemoveDirectory(string path);
    [DllImport("rapi.dll", CharSet = CharSet.Unicode)] public static extern bool CeDeleteFile(string path);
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
    $h = [WmsstvGuiRapi]::CeCreateFile($r, [uint32]0x40000000, 0, [IntPtr]::Zero, 2, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvGuiRapi]::INVALID_HANDLE) { throw "CreateFile($r) err=$([WmsstvGuiRapi]::CeGetLastError())" }
    try {
        for ($off = 0; $off -lt $b.Length; $off += 16384) {
            $len = [Math]::Min(16384, $b.Length - $off)
            $buf = New-Object byte[] $len; [Array]::Copy($b, $off, $buf, 0, $len)
            [uint32]$wr = 0
            if (-not [WmsstvGuiRapi]::CeWriteFile($h, $buf, [uint32]$len, [ref]$wr, [IntPtr]::Zero) -or $wr -ne $len) { throw "WriteFile($r) failed" }
        }
    } finally { [void][WmsstvGuiRapi]::CeCloseHandle($h) }
}
function Pull-Dev([string]$r) {
    $h = [WmsstvGuiRapi]::CeCreateFile($r, [uint32]2147483648, 3, [IntPtr]::Zero, 3, 0x80, [IntPtr]::Zero)
    if ($h -eq [WmsstvGuiRapi]::INVALID_HANDLE) { return $null }
    $ms = New-Object IO.MemoryStream
    try {
        $buf = New-Object byte[] 16384
        while ($true) {
            [uint32]$g = 0
            if (-not [WmsstvGuiRapi]::CeReadFile($h, $buf, [uint32]$buf.Length, [ref]$g, [IntPtr]::Zero) -or $g -eq 0) { break }
            $ms.Write($buf, 0, [int]$g)
        }
        return $ms.ToArray()
    } finally { [void][WmsstvGuiRapi]::CeCloseHandle($h); $ms.Dispose() }
}
function Run-CeGui([string]$exe, [string]$argsStr, [string]$rLog, [int]$toSec) {
    $pi = New-Object WmsstvGuiRapi+PROCESS_INFORMATION
    if (-not [WmsstvGuiRapi]::CeCreateProcess($exe, $argsStr, [IntPtr]::Zero, [IntPtr]::Zero, $false, 0, [IntPtr]::Zero, $null, [IntPtr]::Zero, [ref]$pi)) {
        throw "CeCreateProcess failed err=$([WmsstvGuiRapi]::CeGetLastError())"
    }
    if ($pi.hThread -ne [IntPtr]::Zero)  { [void][WmsstvGuiRapi]::CeCloseHandle($pi.hThread) }
    if ($pi.hProcess -ne [IntPtr]::Zero) { [void][WmsstvGuiRapi]::CeCloseHandle($pi.hProcess) }
    $dl = (Get-Date).AddSeconds($toSec)
    while ((Get-Date) -lt $dl) {
        Start-Sleep -Seconds 1
        $b1 = Pull-Dev $rLog
        if ($null -ne $b1 -and $b1.Length -gt 0) {
            $t1 = [Text.Encoding]::ASCII.GetString($b1)
            if ($t1 -match "GUI_GATE_PASS" -or $t1 -match "GUI_GATE_FAIL") {
                Start-Sleep -Milliseconds 700
                $b2 = Pull-Dev $rLog
                if ($null -ne $b2 -and $b2.Length -eq $b1.Length) { return $t1 }
            }
        }
    }
    throw "Timed out waiting for $rLog"
}

$outWin32   = Join-Path $RepoRoot "tmp\gui_capture\win32"
$outWin32Zh = Join-Path $RepoRoot "tmp\gui_capture\win32_zh"
$outWm6     = Join-Path $RepoRoot "tmp\gui_capture\wm6"
New-Item -ItemType Directory -Force -Path $outWin32   | Out-Null
New-Item -ItemType Directory -Force -Path $outWin32Zh | Out-Null
New-Item -ItemType Directory -Force -Path $outWm6     | Out-Null

Write-Host "=== [1/2] Win32 Desktop Real GUI Capture (en-US + zh-CN) ==="
$p = Start-Process -FilePath $Win32Exe -ArgumentList "--lang en-US --gui-capture `"$SampleWav`" `"$outWin32`"" -Wait -PassThru
if ($p.ExitCode -ne 0) { throw "Win32 en-US GUI capture failed exit=$($p.ExitCode)" }
$logEn = Get-Content (Join-Path $outWin32 "gui_gate.log") -Raw
Write-Host $logEn.Trim()
if ($logEn -notmatch "Lang=en-US" -or $logEn -notmatch "GUI_GATE_PASS") { throw "Win32 en-US GUI gate failed" }
Test-CapturedPng (Join-Path $outWin32 "gui_portrait.png") 0 0
Test-CapturedPng (Join-Path $outWin32 "gui_landscape_480x272.png") 480 272

$pZh = Start-Process -FilePath $Win32Exe -ArgumentList "--lang zh-CN --gui-capture `"$SampleWav`" `"$outWin32Zh`"" -Wait -PassThru
if ($pZh.ExitCode -ne 0) { throw "Win32 zh-CN GUI capture failed exit=$($pZh.ExitCode)" }
$logZh = Get-Content (Join-Path $outWin32Zh "gui_gate.log") -Raw
Write-Host $logZh.Trim()
if ($logZh -notmatch "Lang=zh-CN" -or $logZh -notmatch "GUI_GATE_PASS") { throw "Win32 zh-CN GUI gate failed" }
Test-CapturedPng (Join-Path $outWin32Zh "gui_portrait.png") 0 0
Test-CapturedPng (Join-Path $outWin32Zh "gui_landscape_480x272.png") 480 272

Write-Host "`n=== [2/2] WM6 ARMV4I Emulator Real GUI Capture (Portrait + Landscape + Pure CE5) ==="
[WmsstvGuiRapi]::Connect(30000)
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$rDir = "\Temp\WMSSTV-gui-$stamp"
$rOut = "$rDir\out"
$rExe = "$rDir\WMSSTV.exe"
$rWav = "$rDir\robot36.wav"
try {
    [void][WmsstvGuiRapi]::CeCreateDirectory("\Temp", [IntPtr]::Zero)
    if (-not [WmsstvGuiRapi]::CeCreateDirectory($rDir, [IntPtr]::Zero)) { throw "CeCreateDirectory($rDir) failed" }
    [void][WmsstvGuiRapi]::CeCreateDirectory($rOut, [IntPtr]::Zero)
    Push-Dev $ArmExe $rExe
    Push-Dev $SampleWav $rWav

    $l1 = Run-CeGui $rExe "--gui-capture `"$rWav`" `"$rOut`"" "$rOut\gui_gate.log" $TimeoutSeconds
    Write-Host $l1
    if ($l1 -notmatch "GUI_GATE_PASS") { throw "WM6 portrait/landscape GUI gate failed" }

    Start-Sleep -Seconds 1
    $l2 = Run-CeGui $rExe "--force-ce5-shell --gui-capture `"$rWav`" `"$rOut`"" "$rOut\gui_ce5.log" $TimeoutSeconds
    Write-Host $l2
    if ($l2 -notmatch "GUI_GATE_PASS" -or $l2 -notmatch "ForceCE5=1 AygShell=0") { throw "WM6 CE5 degradation GUI gate failed" }

    foreach ($fn in @("gui_portrait.png", "gui_landscape_480x272.png", "gui_ce5.png")) {
        $bytes = Pull-Dev "$rOut\$fn"
        if ($null -eq $bytes -or $bytes.Length -lt 100) { throw "Failed to pull $fn" }
        [IO.File]::WriteAllBytes((Join-Path $outWm6 $fn), $bytes)
    }
    Test-CapturedPng (Join-Path $outWm6 "gui_portrait.png") 0 0
    Test-CapturedPng (Join-Path $outWm6 "gui_landscape_480x272.png") 480 272
    Test-CapturedPng (Join-Path $outWm6 "gui_ce5.png") 0 0
    Write-Host "`n=== ALL GUI SCREENSHOT GATES PASSED ==="
} finally {
    Start-Sleep -Milliseconds 800
    foreach ($f in @("$rOut\gui_portrait.png","$rOut\gui_landscape_480x272.png","$rOut\gui_ce5.png","$rOut\gui_gate.log","$rOut\gui_ce5.log","$rDir\wmsstv.ini",$rWav,$rExe)) {
        [void][WmsstvGuiRapi]::CeDeleteFile($f)
    }
    [void][WmsstvGuiRapi]::CeRemoveDirectory($rOut)
    [void][WmsstvGuiRapi]::CeRemoveDirectory($rDir)
    [void][WmsstvGuiRapi]::CeRapiUninit()
}
exit 0
