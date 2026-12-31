param([string]$Exe,[string]$Mode,[string]$Out)
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Collections,System.Threading,System.Threading.Thread,System.Runtime.InteropServices -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices; using System.Threading;
public static class M { public struct P { public int X,Y; }
 [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref P p);
 [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
 static bool Has(Bitmap b, int x, Func<Color,bool> f) { for (int y = 0; y < b.Height; y += 4) if (f(b.GetPixel(x, y))) return true; return false; }
 public static void Place(IntPtr h){ SetWindowPos(h,(IntPtr)(-1),60,40,700,760,0x10); }
 public static string Resize(IntPtr h, string f) { Place(h); Thread.Sleep(500); var o = new P(); ClientToScreen(h, ref o); var shots = new List<Bitmap>(); bool stop = false;
  var t = new Thread(() => { while (!Volatile.Read(ref stop)) { var b = new Bitmap(120, 600, PixelFormat.Format32bppRgb); using (var g = Graphics.FromImage(b)) g.CopyFromScreen(o.X + 90, o.Y, 0, 0, b.Size); shots.Add(b); } }); t.Start();
  var sw = System.Diagnostics.Stopwatch.StartNew(); int n = 0; long worst = 0; while (sw.Elapsed.TotalSeconds < 6) { double a = sw.Elapsed.TotalSeconds; long s = sw.ElapsedMilliseconds; SetWindowPos(h,(IntPtr)(-1),60,40,800+(int)(250*Math.Sin(a*3)),800+(int)(120*Math.Sin(a*4)),0x10); worst = Math.Max(worst, sw.ElapsedMilliseconds - s); n++; Thread.Sleep(4); }
  Volatile.Write(ref stop, true); t.Join(); int blue=0, pv=0, green=0; foreach (var b in shots) { bool B=Has(b,4,c=>c.B>200&&c.R<60&&c.G<60), V=Has(b,50,c=>c.R>200&&c.B>200&&c.G<60), G=Has(b,115,c=>c.G>200&&c.R<60&&c.B<60); if(!B)blue++; if(!V)pv++; if(!G)green++; if(!B||!V||!G) b.Save(f); }
  return $"resize: captures {shots.Count}, resizes {n}, worst {worst} ms; missing: bottom layer {blue}, WebView2 {pv}, top layer {green}"; } }
'@
[M]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $psi.RedirectStandardError=$true
$psi.Environment['FLUTTER_ENGINE_SWITCHES']='1'; $psi.Environment['FLUTTER_ENGINE_SWITCH_1']='enable-direct-composition'; $psi.Environment['SYNC_MANUAL']='1'; foreach ($n in 'SYNC_LOAD','SYNC_SOLID','WV_URL') { [void]$psi.Environment.Remove($n) }
if ($Mode -eq 'churn') { $psi.Environment['WV_CHURN']='900' }
$p=[Diagnostics.Process]::Start($psi); $err=$p.StandardError.ReadToEndAsync()
function Stats($t) { $all = Get-CimInstance Win32_Process -Filter "Name='msedgewebview2.exe'"; $ids=@($p.Id); $n=0; do { $k=@($all | ? { $_.ParentProcessId -in $ids -and $_.ProcessId -notin $ids }); $ids+=$k.ProcessId; $n+=$k.Count } while ($k.Count)
  $g=(Get-CimInstance Win32_PerfFormattedData_GPUPerformanceCounters_GPUProcessMemory -Filter "Name LIKE 'pid[_]$($p.Id)[_]%'" | Measure-Object DedicatedUsage -Sum).Sum/1MB; $p.Refresh()
  "$t : webview processes $n, app handles $($p.HandleCount), app GPU $([Math]::Round($g,1)) MB, private $([Math]::Round($p.PrivateMemorySize64/1MB)) MB" ; $script:ids=$ids }
try { for($i=0;$i -lt 60 -and $p.MainWindowHandle -eq 0;$i++){Start-Sleep -Milliseconds 250;$p.Refresh()}; $h=$p.MainWindowHandle; [M]::Place($h)
 if ($Mode -eq 'resize') { Start-Sleep 5; [M]::Resize($h,$Out) } else { 1..5 | % { Start-Sleep 4; Stats "t=$($_*4)s" }; Start-Sleep 4; Stats 'after 10 cycles' }
 [M]::PostMessage($h,0x10,0,0) | Out-Null; $ok=$p.WaitForExit(8000); "closed: $ok, exit code $(if($ok){$p.ExitCode})"; Start-Sleep 3
 if ($Mode -ne 'resize') { "webview processes left: $(@(Get-Process msedgewebview2 -ErrorAction SilentlyContinue | ? { $_.Id -in $ids }).Count)" }
} finally { if(-not $p.HasExited){$p.Kill()} }
$err.Result -split "`n" | ? { $_ -match 'ERROR|FATAL|webview' } | select -First 6
