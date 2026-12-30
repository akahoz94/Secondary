# Measures a GUI process the same way Secondary's --measure does:
# WorkingSet64 / PrivateMemorySize64 / Thread count sampled every 500 ms, plus exe size,
# time-to-window-handle and an optional screenshot of the window rect.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string]$OutJson = "",
    [string]$OutPng = "",
    [int]$WarmupSec = 4,
    [int]$MeasureSec = 6
)

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class W32 {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr hWnd, int nCmdShow);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdcBlt, uint nFlags);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr hWnd, IntPtr hWndInsertAfter, int X, int Y, int cx, int cy, uint uFlags);
}
"@

$exeInfo = Get-Item -LiteralPath $Exe
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $exeInfo.FullName -PassThru
$firstMs = -1
while ($sw.Elapsed.TotalSeconds -lt 20) {
    Start-Sleep -Milliseconds 25
    $p.Refresh()
    if ($p.HasExited) { break }
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) {
        $firstMs = [math]::Round($sw.Elapsed.TotalMilliseconds, 1)
        break
    }
}
if ($p.HasExited) {
    Write-Output ("process exited early, code=" + $p.ExitCode)
    exit 2
}

Start-Sleep -Seconds $WarmupSec

$maxWs = 0.0; $maxPriv = 0.0; $maxThr = 0; $samples = 0
$end = (Get-Date).AddSeconds($MeasureSec)
while ((Get-Date) -lt $end) {
    $p.Refresh()
    if ($p.HasExited) { break }
    $ws = $p.WorkingSet64 / 1MB
    $priv = $p.PrivateMemorySize64 / 1MB
    $thr = $p.Threads.Count
    if ($ws -gt $maxWs) { $maxWs = $ws }
    if ($priv -gt $maxPriv) { $maxPriv = $priv }
    if ($thr -gt $maxThr) { $maxThr = $thr }
    $samples++
    Start-Sleep -Milliseconds 500
}

$pngOk = $false
$rectInfo = $null
if ($OutPng -ne "") {
    try {
        $p.Refresh()
        $h = $p.MainWindowHandle
        [W32]::ShowWindow($h, 5) | Out-Null
        [W32]::SetWindowPos($h, [IntPtr](-1), 0, 0, 0, 0, 0x0003) | Out-Null
        [W32]::SetForegroundWindow($h) | Out-Null
        Start-Sleep -Milliseconds 700
        $r = New-Object W32+RECT
        [W32]::GetWindowRect($h, [ref]$r) | Out-Null
        $w = $r.Right - $r.Left
        $hh = $r.Bottom - $r.Top
        if ($w -gt 0 -and $hh -gt 0) {
            $bmp = New-Object System.Drawing.Bitmap($w, $hh)
            $g = [System.Drawing.Graphics]::FromImage($bmp)
            $hdc = $g.GetHdc()
            $pw = [W32]::PrintWindow($h, $hdc, 2)
            $g.ReleaseHdc($hdc)
            if (-not $pw) {
                $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $hh)))
            }
            $bmp.Save($OutPng, [System.Drawing.Imaging.ImageFormat]::Png)
            $g.Dispose(); $bmp.Dispose()
            $pngOk = $true
            $rectInfo = @{ left = $r.Left; top = $r.Top; width = $w; height = $hh; printWindow = $pw }
        }
    } catch {
        $pngOk = $false
    }
}

$result = [ordered]@{
    ExeBytes         = $exeInfo.Length
    ExeMiB           = [math]::Round($exeInfo.Length / 1MB, 3)
    StartupMs        = $firstMs
    MaxWorkingSetMiB = [math]::Round($maxWs, 3)
    MaxPrivateMiB    = [math]::Round($maxPriv, 3)
    MaxThreads       = $maxThr
    Samples          = $samples
    ScreenshotSaved  = $pngOk
    WindowRect       = $rectInfo
}
$json = $result | ConvertTo-Json -Compress
if ($OutJson -ne "") { Set-Content -LiteralPath $OutJson -Value $json -Encoding ascii }
Write-Output $json

if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force }
