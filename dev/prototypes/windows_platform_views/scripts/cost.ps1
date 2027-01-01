param([string]$Exe, [string]$Name, [string]$Switches = '', [int]$Pv = 0, [string]$Csv, [string]$Shot = '', [switch]$FullScreen)
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Collections,System.Threading,System.Threading.Thread,System.Runtime.InteropServices -TypeDefinition @'
using System; using System.Collections.Generic; using System.Diagnostics; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices; using System.Threading;
public static class M {
  public struct P { public int X,Y; }
  [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref P p);
  [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
  [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint c);
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
  [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
  static double Now => Stopwatch.GetTimestamp() * 1e6 / Stopwatch.Frequency;
  static P o; static double s; static Bitmap b;
  [DllImport("user32.dll", EntryPoint="SetWindowLongPtrW")] static extern IntPtr SetStyle(IntPtr h, int i, IntPtr v);
  [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] static extern int GetSystemMetrics(int i);
  public static void Place(IntPtr h, int w, int t, bool full) {
    if (full) { SetStyle(h, -16, (IntPtr)(-1879048192)); SetStyle(h, -20, IntPtr.Zero); SetWindowPos(h, IntPtr.Zero, 0, 0, GetSystemMetrics(0), GetSystemMetrics(1), 0x20); SetForegroundWindow(h); }
    else SetWindowPos(h, (IntPtr)(-1), 20, 20, w, t, 0x10);
    s = GetDpiForWindow(h) / 96.0; o = new P(); ClientToScreen(h, ref o); b = new Bitmap((int)(16 * 13 * s), 2, PixelFormat.Format32bppRgb); }
  static int Read() { using (var g = Graphics.FromImage(b)) g.CopyFromScreen(o.X, o.Y + (int)(8 * s), 0, 0, b.Size);
    int v = 0; for (int i = 0; i < 13; i++) if (b.GetPixel((int)((16 * i + 8) * s), 0).R > 128) v |= 1 << i; return v; }
  // The time at which each frame number was first seen.
  public static Dictionary<int, double> Frames(double secs) { var r = new Dictionary<int, double>(); double end = Now + secs * 1e6; int first = Read() >> 1;
    while (Now < end) { int f = Read() >> 1; double t = Now; if (f != first && !r.ContainsKey(f)) r[f] = t; } return r; }
  public static List<double> Clicks(IntPtr h, int n) { var c = GetWindow(h, 5); var r = new List<double>(); var rnd = new Random(1);
    var at = (IntPtr)((600 << 16) | 600);
    for (int i = 0; i < n; i++) { Thread.Sleep(60 + rnd.Next(40)); int before = Read() & 1; double spin = Now + rnd.Next(16700); while (Now < spin) { }
      double t = Now; PostMessage(c, 0x201, (IntPtr)1, at); PostMessage(c, 0x202, IntPtr.Zero, at);
      while ((Read() & 1) == before) if (Now - t > 1e6) { r.Add(-1); goto next; } r.Add((Now - t) / 1000); next:; } return r; }
  public static void Save(string f, int w, int t) { using var x = new Bitmap(w, t); using (var g = Graphics.FromImage(x)) g.CopyFromScreen(20, 20, 0, 0, x.Size); x.Save(f); }
}
'@
[M]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$log = [IO.Path]::GetTempFileName(); $sw = @($Switches -split ',' | Where-Object { $_ })
$dwm = (Get-Process dwm | Where-Object SessionId -eq (Get-Process -Id $PID).SessionId).Id
function Mem([int]$id) { $r = @{}; foreach ($i in (Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter "Name LIKE 'pid[_]${id}[_]%'")) { $r.D += $i.DedicatedUsage/1MB; $r.S += $i.SharedUsage/1MB; $r.C += $i.TotalCommitted/1MB }; $r }
function Gpu([int]$id) { $t = 0; foreach ($i in (Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -Filter "Name LIKE 'pid[_]${id}[_]%'")) { $t += $i.UtilizationPercentage }; $t }
function Adapter { ((Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUAdapterMemory | Measure-Object DedicatedUsage -Sum).Sum) / 1MB }
$dwm0 = Mem $dwm; $ad0 = Adapter
$psi = [Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute = $false; $psi.RedirectStandardError = $true
$psi.Environment['COST_PV'] = "$Pv"; $psi.Environment['COST_LOG'] = $log; $psi.Environment['COST_SECONDS'] = '13'
$psi.Environment['FLUTTER_ENGINE_SWITCHES'] = "$($sw.Count)"; $i = 1; foreach ($x in $sw) { $psi.Environment["FLUTTER_ENGINE_SWITCH_$i"] = $x; $i++ }
$p = [Diagnostics.Process]::Start($psi); $err = $p.StandardError.ReadToEndAsync()
try {
  for ($i = 0; $i -lt 80 -and $p.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 100; $p.Refresh() }
  $h = $p.MainWindowHandle; [M]::Place($h, 1600, 1000, $FullScreen); Start-Sleep 2; [M]::Place($h, 1600, 1000, $FullScreen)
  $seen = [M]::Frames(4)
  $cpu0 = $p.TotalProcessorTime; $t0 = [Diagnostics.Stopwatch]::StartNew()
  $g = 1..3 | ForEach-Object { [pscustomobject]@{ a = Gpu $p.Id; d = Gpu $dwm }; Start-Sleep -Milliseconds 500 }
  $m = Mem $p.Id; $dm = Mem $dwm; $ad = Adapter; $p.Refresh(); $cpu = ($p.TotalProcessorTime - $cpu0).TotalMilliseconds / $t0.ElapsedMilliseconds * 100
  if ($Shot) { [M]::Save($Shot, 1600, 1000) }
  while (-not (Select-String -Path $log -Pattern '^I ' -Quiet)) { Start-Sleep -Milliseconds 200; if ($p.HasExited) { throw 'exited' } }
  Start-Sleep 1; $clicks = [M]::Clicks($h, 40)
} finally { if (-not $p.HasExited) { $p.Kill() } }
$stamp = @{}; $raster = [Collections.Generic.List[double]]::new(); $lo = ($seen.Values | Measure-Object -Minimum).Minimum; $hi = ($seen.Values | Measure-Object -Maximum).Maximum
foreach ($l in [IO.File]::ReadAllLines($log)) { $f = $l -split ' '; if ($f[0] -eq 'F') { $stamp[[int]$f[1] -band 4095] = [double]$f[2] } elseif ($f[0] -eq 'R' -and [double]$f[1] -ge $lo -and [double]$f[1] -le $hi) { $raster.Add([double]$f[2] / 1000) } elseif ($f[0] -eq 'E') { "error: $l" } }
$lat = @(foreach ($k in $seen.Keys) { if ($stamp.ContainsKey($k)) { ($seen[$k] - $stamp[$k]) / 1000 } }) | Sort-Object
function Pct($a, $q) { $a = @($a | Sort-Object); if ($a.Count) { [Math]::Round($a[[int](($a.Count - 1) * $q)], 1) } else { -1 } }
$ok = @($clicks | Where-Object { $_ -ge 0 })
$r = [pscustomobject]@{ Name = $Name; Fps = [Math]::Round($seen.Count / (($hi - $lo) / 1e6), 1); Frame50 = Pct $lat .5; Frame95 = Pct $lat .95; Click50 = Pct $ok .5; Click95 = Pct $ok .95; Lost = $clicks.Count - $ok.Count
  Raster50 = Pct $raster .5; Raster95 = Pct $raster .95; Cpu = [Math]::Round($cpu, 0); Gpu = [Math]::Round(($g.a | Measure-Object -Average).Average, 1); DwmGpu = [Math]::Round(($g.d | Measure-Object -Average).Average, 1)
  Ded = [Math]::Round($m.D, 1); Shared = [Math]::Round($m.S, 1); Commit = [Math]::Round($m.C, 1); DwmDed = [Math]::Round($dm.D - $dwm0.D, 1); AdapterDed = [Math]::Round($ad - $ad0, 1); DwmCommit = [Math]::Round($dm.C - $dwm0.C, 1) }
($r | ConvertTo-Json -Compress); if ($Csv) { $r | Export-Csv $Csv -Append }
$err.Result -split "`n" | Where-Object { $_ -match 'ERROR|FATAL' } | Select-Object -First 3
Remove-Item $log
