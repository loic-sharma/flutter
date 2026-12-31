param([string]$Exe, [string]$Out, [string[]]$Switches = @(), [double]$Seconds = 5)
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Collections,System.Threading,System.Threading.Thread,System.Runtime.InteropServices,Microsoft.Win32.Primitives -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices; using System.Threading;
public static class M {
  public struct R { public int L,T,Rt,B; } public struct P { public int X,Y; }
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out R r);
  [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref P p);
  [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
  [DllImport("dwmapi.dll")] static extern int DwmFlush();
  // Resizes from the right edge while recording a strip at the top of the client area once per composition.
  public static string Run(IntPtr h, string file, double secs) {
    SetWindowPos(h, (IntPtr)(-1), 60, 60, 700, 500, 0x10); Thread.Sleep(500);
    var o = new P(); ClientToScreen(h, ref o);
    const int W = 1200, H = 3; var shots = new List<Bitmap>(); bool stop = false;
    var t = new Thread(() => { while (!Volatile.Read(ref stop)) { DwmFlush();
      var b = new Bitmap(W, H, PixelFormat.Format32bppRgb); using (var g = Graphics.FromImage(b)) g.CopyFromScreen(o.X, o.Y + 20, 0, 0, b.Size); shots.Add(b); } });
    t.Start(); var sw = System.Diagnostics.Stopwatch.StartNew(); int n = 0; long worst = 0;
    while (sw.Elapsed.TotalSeconds < secs) { double a = sw.Elapsed.TotalSeconds; int w = 850 + (int)(250 * Math.Sin(a * 3));
      long s = sw.ElapsedMilliseconds; SetWindowPos(h, (IntPtr)(-1), 60, 60, w, 500, 0x10); worst = Math.Max(worst, sw.ElapsedMilliseconds - s); n++; Thread.Sleep(4); }
    Volatile.Write(ref stop, true); t.Join();
    int bad = 0, black = 0; var m = new Bitmap(W, shots.Count * H); using (var g = Graphics.FromImage(m))
      for (int i = 0; i < shots.Count; i++) { g.DrawImageUnscaled(shots[i], 0, i * H);
        var c = shots[i].GetPixel(20, 1); var d = shots[i].GetPixel(120, 1);
        if (!(c.R > 240 && c.G < 15 && c.B < 15) || d.R < 240 || d.G < 240) { bad++; if (c.R < 40 && c.G < 40 && c.B < 40) black++; } }
    m.Save(file); return $"captures {shots.Count}, resizes {n}, worst resize {worst} ms, flashed {bad} (black {black})"; }
}
'@
[M]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$psi = [Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute = $false; $psi.RedirectStandardError = $true
if ($Switches.Count) { $psi.Environment['FLUTTER_ENGINE_SWITCHES'] = "$($Switches.Count)"
  for ($i = 0; $i -lt $Switches.Count; $i++) { $psi.Environment["FLUTTER_ENGINE_SWITCH_$($i+1)"] = $Switches[$i] } }
else { $psi.Environment.Remove('FLUTTER_ENGINE_SWITCHES') | Out-Null }
$p = [Diagnostics.Process]::Start($psi); $err = $p.StandardError.ReadToEndAsync()
try { for ($i = 0; $i -lt 60 -and $p.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 250; $p.Refresh() }
  Start-Sleep 3; "$(Split-Path $Out -Leaf): " + [M]::Run($p.MainWindowHandle, $Out, $Seconds)
} finally { if (-not $p.HasExited) { $p.Kill() } }
if ($err.Result) { $err.Result.Substring(0, [Math]::Min(400, $err.Result.Length)) }
