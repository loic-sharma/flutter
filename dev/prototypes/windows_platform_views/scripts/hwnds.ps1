param([string]$Exe,[string]$Data)
Add-Type -TypeDefinition @'
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class W { public delegate bool CB(IntPtr h, IntPtr l); public struct R { public int L,T,Rt,B; }
 [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, CB c, IntPtr l);
 [DllImport("user32.dll")] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
 [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h, uint f);
 [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out R r);
 [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
 public static List<string> Kids(IntPtr h){ var o=new List<string>(); EnumChildWindows(h,(c,l)=>{ var s=new StringBuilder(99); GetClassName(c,s,99); uint p; GetWindowThreadProcessId(c,out p); R r; GetWindowRect(c,out r); o.Add($"{c} {s} pid {p} parent {GetAncestor(c,1)} visible {IsWindowVisible(c)} size {r.Rt-r.L}x{r.B-r.T}"); return true; },IntPtr.Zero); return o; } }
'@
$psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $e=$psi.Environment; [void]$e.Remove('SYNC_LOAD'); $e['SYNC_MANUAL']='1'; $e['WV_DATA']=$Data; $e['FLUTTER_ENGINE_SWITCHES']='1'; $e['FLUTTER_ENGINE_SWITCH_1']='enable-direct-composition'
$p=[Diagnostics.Process]::Start($psi); try { Start-Sleep 6; $p.Refresh(); "app pid $($p.Id) window $($p.MainWindowHandle)"; [W]::Kids($p.MainWindowHandle) } finally { $p.Kill() }
