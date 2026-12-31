param([string]$Exe,[string]$Out,[string]$Switches)
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Threading,System.Threading.Thread -TypeDefinition @'
using System; using System.Drawing; using System.Runtime.InteropServices;
public static class L { [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
 [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
 public static void Go(IntPtr h, string f){ SetWindowPos(h,(IntPtr)(-1),60,40,700,760,0x10); for(int i=0;i<3;i++){ System.Threading.Thread.Sleep(730); using var b=new Bitmap(700,760); using(var g=Graphics.FromImage(b)) g.CopyFromScreen(60,40,0,0,b.Size); b.Save(f+i+".png"); } } }
'@
[L]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $psi.RedirectStandardError=$true; $psi.RedirectStandardOutput=$true
$sw=@($Switches -split ',' | ? {$_}); $psi.Environment['FLUTTER_ENGINE_SWITCHES']="$($sw.Count)"; $i=1; foreach($x in $sw){$psi.Environment["FLUTTER_ENGINE_SWITCH_$i"]=$x;$i++}
$p=[Diagnostics.Process]::Start($psi); $e=$p.StandardError.ReadToEndAsync(); $o=$p.StandardOutput.ReadToEndAsync()
try{ for($i=0;$i -lt 60 -and $p.MainWindowHandle -eq 0;$i++){Start-Sleep -Milliseconds 250;$p.Refresh()}; Start-Sleep 6; [L]::Go($p.MainWindowHandle,$Out) } finally { if(-not $p.HasExited){$p.Kill()} }
($e.Result+$o.Result) -split "`n" | Select-Object -First 45
