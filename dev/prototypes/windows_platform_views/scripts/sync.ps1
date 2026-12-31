param([string]$Exe, [string]$Out, [string]$Switches = '', [int]$Load = 0, [double]$Seconds = 8, [switch]$Solid)
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Collections,System.Linq,System.Threading,System.Threading.Thread,System.Runtime.InteropServices,Microsoft.Win32.Primitives -TypeDefinition @'
using System; using System.Collections.Generic; using System.Drawing; using System.Drawing.Imaging; using System.Linq; using System.Runtime.InteropServices;
public static class M {
  public struct P { public int X,Y; }
  [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref P p);
  [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
  [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
  [DllImport("dwmapi.dll")] static extern int DwmFlush();
  static int Top(Bitmap b, int x, Color c) { for (int y = 0; y < b.Height; y++) { var p = b.GetPixel(x, y);
      if (Math.Abs(p.R - c.R) < 60 && Math.Abs(p.G - c.G) < 60 && Math.Abs(p.B - c.B) < 60) return y; } return -1; }
  public static string Run(IntPtr h, string file, double secs) {
    double s = GetDpiForWindow(h) / 96.0; int H = (int)(700 * s), W = (int)(400 * s);
    SetWindowPos(h, (IntPtr)(-1), 60, 40, (int)(700 * s), H + 60, 0x10); System.Threading.Thread.Sleep(1000);
    var o = new P(); ClientToScreen(h, ref o); var shots = new List<Bitmap>(); var sw = System.Diagnostics.Stopwatch.StartNew();
    // Three narrow columns in one contiguous copy, so that they come from the same composition.
    int x0 = (int)(90 * s), w = (int)(120 * s);
    while (sw.Elapsed.TotalSeconds < secs) { var b = new Bitmap(w, H, PixelFormat.Format32bppRgb);
      using (var g = Graphics.FromImage(b)) g.CopyFromScreen(o.X + x0, o.Y, 0, 0, b.Size); shots.Add(b); }
    double took = sw.Elapsed.TotalSeconds;
    int cb = (int)(4 * s), cp = (int)(50 * s), cg = (int)(115 * s), last = -999, moved = 0, missing = 0, worst = -1; var pv = new List<int>(); var ov = new List<int>();
    for (int i = 0; i < shots.Count; i++) { int b = Top(shots[i], cb, Color.Blue), p = Top(shots[i], cp, Color.Magenta), g = Top(shots[i], cg, Color.Lime);
      if (b < 0 || p < 0 || g < 0) { missing++; if (worst < 0) worst = i; continue; }
      if (b != last) moved++; last = b; if (pv.Count > 0 && Math.Abs(p - b) > pv.Max()) worst = i; pv.Add(Math.Abs(p - b)); ov.Add(Math.Abs(g - b)); }
    if (worst >= 0) shots[worst].Save(file);
    int n = Math.Max(1, moved); Func<List<int>, string> d = l => $"{l.Count(v => v > 1)} off (max {(l.Count > 0 ? l.Max() : -1)} px)";
    return (moved < 50 ? "INVALID, not moving: " : "") + $"captures {shots.Count} in {took:F1}s, moved {moved}, missing {missing}; platform view {d(pv)}; top Flutter layer {d(ov)}"; }
}
'@
[M]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$sw = $Switches -split ',' | Where-Object { $_ }
$psi = [Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute = $false; $psi.RedirectStandardError = $true
$psi.Environment['SYNC_LOAD'] = "$Load"; $psi.Environment['SYNC_MANUAL'] = '0'; $psi.Environment['SYNC_SOLID'] = $Solid ? '1' : '0'; [void]$psi.Environment.Remove('WV_URL'); $psi.Environment['FLUTTER_ENGINE_SWITCHES'] = "$(@($sw).Count)"
$i = 1; foreach ($x in $sw) { $psi.Environment["FLUTTER_ENGINE_SWITCH_$i"] = $x; $i++ }
$p = [Diagnostics.Process]::Start($psi); $err = $p.StandardError.ReadToEndAsync()
try { for ($i = 0; $i -lt 60 -and $p.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 250; $p.Refresh() }
  Start-Sleep 6; "$(Split-Path $Out -Leaf): " + [M]::Run($p.MainWindowHandle, $Out, $Seconds)
} finally { if (-not $p.HasExited) { $p.Kill() } }
$err.Result -split "`n" | Where-Object { $_ -match 'ERROR|FATAL|Exception' } | Select-Object -First 5
