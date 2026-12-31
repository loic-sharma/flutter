param([string]$Exe,[string]$Data,[string]$Out,[string]$Extra='',[ValidateSet('main','hard','scrolled')][string]$Steps='main')
Add-Type -ReferencedAssemblies System.Drawing.Common,System.Private.Windows.Core,System.Private.Windows.GdiPlus,System.Drawing.Primitives,System.Runtime,System.Collections,System.Threading,System.Threading.Thread,System.Runtime.InteropServices,System.Linq -TypeDefinition @'
using System; using System.Text; using System.Drawing; using System.Threading; using System.Runtime.InteropServices;
public static class I { public struct P { public int X,Y; } public struct R { public int L,T,Rt,B; } public struct G { public int cb,flags; public IntPtr active,focus,capture,menu,move,caret; public R rc; }
 public struct C { public int cb,flags; public IntPtr h; public P p; }
 [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint c);
 [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref P p);
 [DllImport("user32.dll")] static extern bool GetCursorPos(out P p);
 [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] static extern bool GetCursorInfo(ref C c);
 [DllImport("user32.dll")] static extern IntPtr LoadCursor(IntPtr h, IntPtr id);
 [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int t, uint f);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
 [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint t, ref G g);
 [DllImport("user32.dll")] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr c);
 [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr h);
 [DllImport("user32.dll")] static extern bool AttachThreadInput(uint a, uint b, bool c); [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
 public static void Front(IntPtr h){ uint p; uint t=GetWindowThreadProcessId(GetForegroundWindow(),out p), me=GetCurrentThreadId(); if(t!=me) AttachThreadInput(me,t,true); SetForegroundWindow(h); if(t!=me) AttachThreadInput(me,t,false); }
 public static IntPtr V; static double s;
 public static void Init(IntPtr h){ SetWindowPos(h,(IntPtr)(-1),40,40,760,760,0x10); V=GetWindow(h,5); s=GetDpiForWindow(h)/96.0; }
 static IntPtr L(double x,double y)=>(IntPtr)(((int)(y*s)<<16)|((int)(x*s)&0xffff));
 public static void Move(double x,double y,int w=0){ PostMessage(V,0x200,(IntPtr)w,L(x,y)); Thread.Sleep(60); }
 public static void Click(double x,double y,uint m=0x201,int w=1){ Move(x,y); PostMessage(V,m,(IntPtr)w,L(x,y)); Thread.Sleep(40); PostMessage(V,m+1,IntPtr.Zero,L(x,y)); Thread.Sleep(450); }
 public static void Drag(double x,double y,double dx){ Move(x,y); PostMessage(V,0x201,(IntPtr)1,L(x,y)); Thread.Sleep(40); for(int i=1;i<=5;i++) Move(x+dx*i/5,y,1); PostMessage(V,0x202,IntPtr.Zero,L(x+dx,y)); Thread.Sleep(300); }
 // Moves the real cursor briefly, because Flutter reads its position.
 public static string Wheel(double x,double y,int d){ P o,q=new P(); GetCursorPos(out o); ClientToScreen(V,ref q); int sx=q.X+(int)(x*s), sy=q.Y+(int)(y*s); SetCursorPos(sx,sy); Thread.Sleep(80); PostMessage(V,0x20A,(IntPtr)(d<<16),(IntPtr)((sy<<16)|(sx&0xffff))); Thread.Sleep(250); var c=Cursor(); SetCursorPos(o.X,o.Y); Thread.Sleep(200); return c; }
 public static string CursorAt(double x,double y){ P o,q=new P(); GetCursorPos(out o); ClientToScreen(V,ref q); SetCursorPos(q.X+(int)(x*s),q.Y+(int)(y*s)); Thread.Sleep(300); var c=Cursor(); SetCursorPos(o.X,o.Y); return c; }
 static string Cursor(){ var c=new C(); c.cb=Marshal.SizeOf(c); GetCursorInfo(ref c); foreach (var (n,i) in new[]{("arrow",32512),("ibeam",32513),("move",32646),("hand",32649)}) if (LoadCursor(IntPtr.Zero,(IntPtr)i)==c.h) return n; return c.h.ToString(); }
 public static IntPtr Focus(){ uint p; var g=new G(); g.cb=Marshal.SizeOf(g); GetGUIThreadInfo(GetWindowThreadProcessId(V,out p),ref g); return g.focus; }
 public static string FocusName(){ var f=Focus(); if(f==IntPtr.Zero) return "none"; var b=new StringBuilder(99); GetClassName(f,b,99); return b.ToString(); }
 public static void Type(string t){ foreach(char c in t){ PostMessage(Focus(),0x102,(IntPtr)c,(IntPtr)1); Thread.Sleep(40);} Thread.Sleep(300); }
 public static void Save(string f){ var q=new P(); ClientToScreen(V,ref q); using var b=new Bitmap(744,720); using(var g=Graphics.FromImage(b)) g.CopyFromScreen(q.X,q.Y,0,0,b.Size); b.Save(f); }
}
'@
[I]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null
$log="$Out.log"; Set-Content $log '' -NoNewline
$psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $psi.RedirectStandardError=$true; $e=$psi.Environment; $e['DEMO_LOG']=$log; $e['WV_DATA']=$Data; [void]$e.Remove('WV_URL'); $e['FLUTTER_ENGINE_SWITCHES']='1'; $e['FLUTTER_ENGINE_SWITCH_1']='enable-direct-composition'
foreach($kv in ($Extra -split ';' | ? {$_})) { $k,$v=$kv -split '=',2; $e[$k]=$v }
$p=[Diagnostics.Process]::Start($psi); $err=$p.StandardError.ReadToEndAsync(); $script:seen=0
function Step($name,[scriptblock]$do){ $r=& $do; $l=@(Get-Content $log); $new=@($l | select -Skip $script:seen); $script:seen=$l.Count; "{0,-34} focus={1,-20} {2} {3}" -f $name,[I]::FocusName(),$r,($new -join ' | ') }
try { for($i=0;$i -lt 60 -and $p.MainWindowHandle -eq 0;$i++){Start-Sleep -Milliseconds 250;$p.Refresh()}; $h=$p.MainWindowHandle; [I]::Init($h); Start-Sleep 5
 "foreground is demo: $([I]::GetForegroundWindow() -eq $h)"
 . "$PSScriptRoot/input_steps_$Steps.ps1"
} finally { if(-not $p.HasExited){$p.Kill()} }
$err.Result -split "`n" | ? { $_ -match 'ERROR|FATAL' } | select -First 6
