# Runs game\Flight\Flight.exe with our dinput.dll for a few seconds, then closes it and prints the log.
# Usage: pwsh -File tools/run_test.ps1 [-Seconds 30] [-Shots 5] [-Test "8:OK 20:KEY=P"] [-Level 2] [-Windows 10]
#   -Shots n    the DLL saves the game's 640x480 frame every n seconds in game\Flight\shots
#   -Test       scripted input, timed from the moment the game window exists (actions in wrapper\src\input.c)
#   -Windows n  every n seconds also saves the game's windows as they are on screen (scaled) to scratch\windows
#   -Game dir   runs Flight.exe in another folder (e.g. dist\Pro Pilot\Flight)
param([int]$Seconds = 30, [int]$Shots = 0, [string]$Test = "", [int]$Level = 2, [int]$Windows = 0, [string]$Game = "")
$root = Split-Path -Parent $PSScriptRoot
$game = if ($Game) { (Resolve-Path $Game).Path } else { Join-Path $root "game\Flight" }
$env:PP_LOG_LEVEL = $Level
if ($Shots) { $env:PP_SHOTS = $Shots; Remove-Item (Join-Path $game "shots") -Recurse -ErrorAction SilentlyContinue } else { Remove-Item Env:PP_SHOTS -ErrorAction SilentlyContinue }
if ($Test) { $env:PP_TEST = $Test } else { Remove-Item Env:PP_TEST -ErrorAction SilentlyContinue }
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Collections.Generic;
public static class W {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern int GetWindowTextA(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern int GetClassNameA(IntPtr h, StringBuilder s, int n);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int l, t, r, b; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  public static List<IntPtr> Of(uint pid) { var l = new List<IntPtr>(); EnumWindows((h, x) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) l.Add(h); return true; }, IntPtr.Zero); return l; }
}
"@
function Save-Windows($procid, $prefix) {
    $i = 0
    foreach ($h in [W]::Of($procid)) {
        $r = New-Object W+RECT; [W]::GetWindowRect($h, [ref]$r) | Out-Null
        $t = New-Object System.Text.StringBuilder 256; [W]::GetWindowTextA($h, $t, 256) | Out-Null
        $c = New-Object System.Text.StringBuilder 256; [W]::GetClassNameA($h, $c, 256) | Out-Null
        Write-Output ("  window '{0}' class {1} at {2},{3} {4}x{5}" -f $t, $c, $r.l, $r.t, ($r.r - $r.l), ($r.b - $r.t))
        $w = [Math]::Max(1, $r.r - $r.l); $hh = [Math]::Max(1, $r.b - $r.t)
        $bmp = New-Object System.Drawing.Bitmap $w, $hh
        $g = [System.Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc()
        [W]::PrintWindow($h, $dc, 2) | Out-Null
        $g.ReleaseHdc($dc); $bmp.Save("$prefix-w$i.png", [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
        $i++
    }
}
$wdir = Join-Path $root "scratch\windows"
if ($Windows) { Remove-Item $wdir -Recurse -ErrorAction SilentlyContinue; New-Item -ItemType Directory $wdir | Out-Null }
$t0 = Get-Date
$p = Start-Process -FilePath (Join-Path $game "Flight.exe") -WorkingDirectory $game -PassThru
$next = $Windows
while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
    if ($p.WaitForExit(250)) { break }
    $el = ((Get-Date) - $t0).TotalSeconds
    if ($Windows -and $el -ge $next) {
        Write-Output ("{0:n0}s:" -f $el); Save-Windows $p.Id (Join-Path $wdir ("{0:d3}" -f [int]$el)); $next += $Windows
    }
}
if ($p.HasExited) { Write-Output ("game exited after {0:n1}s with code 0x{1:X8}" -f ((Get-Date) - $t0).TotalSeconds, $p.ExitCode) }
else { Write-Output "game still running after $Seconds s: closing it"; Stop-Process -Id $p.Id -Force }
Start-Sleep -Seconds 1
Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $t0 } -ErrorAction SilentlyContinue |
    ForEach-Object { "WER: " + (($_.Message -split "`n")[0..4] -join " | ") }
$log = Join-Path $game "ProPilotRevived.log"
if (Test-Path $log) { Get-Content $log | Select-Object -Last 60 }
