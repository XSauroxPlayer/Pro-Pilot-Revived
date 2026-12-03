# Runs game\Flight.exe for a few seconds, saves screenshots of the desktop and of the game's windows, then closes it.
# Usage: pwsh -File tools/run_raw.ps1 [-Seconds 20] [-Every 4] [-Out scratch\shots]
# -Ok "8 12": at those seconds, presses OK (WM_COMMAND IDOK) on every dialog of the game
param([int]$Seconds = 20, [int]$Every = 4, [string]$Out = "scratch\shots", [string]$Exe = "Flight.exe", [string]$Ok = "")
$root = Split-Path -Parent $PSScriptRoot
$game = Join-Path $root "game\Flight"
$out = Join-Path $root $Out
Remove-Item $out -Recurse -ErrorAction SilentlyContinue; New-Item -ItemType Directory $out | Out-Null
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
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
  [DllImport("user32.dll")] public static extern IntPtr PostMessageA(IntPtr h, uint m, IntPtr w, IntPtr l);
  public static List<IntPtr> Of(uint pid) { var l = new List<IntPtr>(); EnumWindows((h, x) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) l.Add(h); return true; }, IntPtr.Zero); return l; }
}
"@
function Save-Screen($path) {
    try {
        $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
        $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($b.Left, $b.Top, 0, 0, $bmp.Size)
        $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
    } catch { Write-Output "screen capture failed: $($_.Exception.InnerException.Message)" }
}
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
$t0 = Get-Date
$p = Start-Process -FilePath (Join-Path $game $Exe) -WorkingDirectory $game -PassThru
$n = 0
$oks = @($Ok -split " " | Where-Object { $_ } | ForEach-Object { [double]$_ })
$next = $Every
while (((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
    if ($p.WaitForExit(250)) { break }
    $el = ((Get-Date) - $t0).TotalSeconds
    if ($oks.Count -and $el -ge $oks[0]) {
        $oks = @($oks | Select-Object -Skip 1)
        foreach ($h in [W]::Of($p.Id)) {
            $c = New-Object System.Text.StringBuilder 64; [W]::GetClassNameA($h, $c, 64) | Out-Null
            if ($c.ToString() -eq "#32770") { [W]::PostMessageA($h, 0x111, [IntPtr]1, [IntPtr]::Zero) | Out-Null; Write-Output ("{0:n1}s: OK on a dialog" -f $el) }
        }
    }
    if ($el -lt $next) { continue }
    $next += $Every
    $n++; $name = Join-Path $out ("shot{0:d2}" -f $n)
    Write-Output ("{0:n0}s:" -f ((Get-Date) - $t0).TotalSeconds)
    Save-Screen "$name.png"; Save-Windows $p.Id $name
}
if ($p.HasExited) { Write-Output ("exited after {0:n1}s code 0x{1:X8}" -f ((Get-Date) - $t0).TotalSeconds, $p.ExitCode) }
else { Write-Output "still running after $Seconds s: killing"; Stop-Process -Id $p.Id -Force }
Start-Sleep 1
Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $t0 } -ErrorAction SilentlyContinue |
    ForEach-Object { "WER: " + (($_.Message -split "`n")[0..4] -join " | ") }
