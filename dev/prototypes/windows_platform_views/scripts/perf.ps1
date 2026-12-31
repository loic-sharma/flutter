param([string]$Exe,[int]$Load,[int]$Dcomp,[string]$Data)
$log=[IO.Path]::GetTempFileName(); $psi=[Diagnostics.ProcessStartInfo]::new($Exe); $psi.UseShellExecute=$false; $psi.RedirectStandardError=$true
$e=$psi.Environment; $e['PERF_LOG']=$log; $e['SYNC_LOAD']="$Load"; $e['SYNC_MANUAL']='0'; [void]$e.Remove('SYNC_SOLID'); $e['WV_URL']='https://flutter.dev'; $e['WV_DATA']=$Data; $e['FLUTTER_ENGINE_SWITCHES']="$Dcomp"; $e['FLUTTER_ENGINE_SWITCH_1']='enable-direct-composition'
$p=[Diagnostics.Process]::Start($psi); $err=$p.StandardError.ReadToEndAsync()
try { Start-Sleep 13 } finally { if(-not $p.HasExited){$p.Kill()} }
$r=@([IO.File]::ReadAllLines($log) | ? { ($_ -split ' ').Count -eq 3 } | % { ,[double[]]($_ -split ' ') }); $end=$r[-1][0]; $r=@($r | ? { $_[0] -gt $end-6e6 })
function P($i,$q){ $a=@($r | % { $_[$i]/1000 } | sort); [Math]::Round($a[[int](($a.Count-1)*$q)],1) }
"load $Load dcomp ${Dcomp}: $([Math]::Round($r.Count/6,1)) fps; build median $(P 1 .5) p95 $(P 1 .95) ms; raster median $(P 2 .5) p95 $(P 2 .95) ms"
Remove-Item $log
