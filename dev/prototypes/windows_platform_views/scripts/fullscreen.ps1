# Runs the cost demo full screen and counts the frames that Windows shows
# directly and those that DWM composes. Direct flips can include other apps.
# Needs an administrator or a member of Performance Log Users.
param([string]$Exe,[string]$Name,[string]$Switches='',[int]$Pv=0,[int]$Seconds=4)
$ErrorActionPreference = 'Stop'
Add-Type -Namespace W -Name U -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetWindowPos(System.IntPtr h, System.IntPtr a, int x, int y, int w, int t, uint f);
[DllImport("user32.dll", EntryPoint="SetWindowLongPtrW")] public static extern System.IntPtr SetStyle(System.IntPtr h, int i, System.IntPtr v);
[DllImport("user32.dll")] public static extern bool SetForegroundWindow(System.IntPtr h);
[DllImport("user32.dll")] public static extern System.IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(System.IntPtr c);
[DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
'@
[void][W.U]::SetProcessDpiAwarenessContext([IntPtr](-4))
$sys="$env:SystemRoot\System32"; $log=[IO.Path]::GetTempFileName(); $sw=@($Switches -split ',' | ?{$_})
$psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $psi.RedirectStandardError=$true
$psi.Environment['COST_PV']="$Pv"; $psi.Environment['COST_LOG']=$log; $psi.Environment['COST_SECONDS']='30'; $psi.Environment['FLUTTER_ENGINE_SWITCHES']="$($sw.Count)"; $i=1; foreach($x in $sw){$psi.Environment["FLUTTER_ENGINE_SWITCH_$i"]=$x;$i++}
$p=[Diagnostics.Process]::Start($psi); $e=$p.StandardError.ReadToEndAsync()
try { for($i=0;$i -lt 80 -and $p.MainWindowHandle -eq 0;$i++){Start-Sleep -Milliseconds 100;$p.Refresh()}; $h=$p.MainWindowHandle; Start-Sleep 1
 [void][W.U]::SetStyle($h,-16,[IntPtr]0x90000000L); [void][W.U]::SetStyle($h,-20,[IntPtr]0); [void][W.U]::SetWindowPos($h,[IntPtr]0,0,0,[W.U]::GetSystemMetrics(0),[W.U]::GetSystemMetrics(1),0x20); [void][W.U]::SetForegroundWindow($h); Start-Sleep 3
 "$Name foreground: $([W.U]::GetForegroundWindow() -eq $h)"
 $etl="$([IO.Path]::GetTempPath())fsdemo_$PID.etl"
 & "$sys\logman.exe" start fsdemo_$PID -ets -o $etl -p Microsoft-Windows-DxgKrnl 0x8000001 4 -bs 1024 -nb 32 128 | Out-Null; if ($LASTEXITCODE) { throw "Could not start the trace." }
 Start-Sleep $Seconds; & "$sys\logman.exe" stop fsdemo_$PID -ets | Out-Null
} finally { if(-not $p.HasExited){$p.Kill()} }
$reader = [Diagnostics.Eventing.Reader.EventLogReader]::new([Diagnostics.Eventing.Reader.EventLogQuery]::new($etl, 'FilePath', '*[System[(EventID=252 or EventID=266)]]'))
$count = @{}; while ($event = $reader.ReadEvent()) { $count[$event.Id]++ }; $reader.Dispose(); Remove-Item $etl
"$Name direct flips $([int]$count[266]), DWM flips $([int]$count[252]) in $Seconds s"
Remove-Item $log
