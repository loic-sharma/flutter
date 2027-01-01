# Builds and runs the full-screen control app, which shows what Windows can do
# without Flutter. Prints how frames were shown and the present to screen time.
# Mode starts with "hwnd" or "dcomp". With "dcomp", add any of "tree", "child",
# "premul" and "surface". Surfaces have no latency result.
param([string]$Mode = 'dcomp')
$ErrorActionPreference = 'Stop'
$out = "$(Split-Path $PSScriptRoot)/build/fullscreen_control"; $exe = "$out/control.exe"; $source = "$(Split-Path $PSScriptRoot)/fullscreen_control/main.cpp"
if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt (Get-Item $source).LastWriteTime) {
  New-Item -ItemType Directory -Force $out | Out-Null
  $vs = & "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe" -latest -property installationPath
  cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && cl /nologo /EHsc /O2 /Fo`"$out/`" /Fe`"$exe`" `"$source`" /link /SUBSYSTEM:WINDOWS d3d11.lib dxgi.lib dcomp.lib user32.lib" | Out-Host
  if (-not (Test-Path $exe)) { throw 'The build failed.' }
}
$result = "$out/lat.txt"; if (Test-Path $result) { Remove-Item $result }
$logman = "$env:SystemRoot/System32/logman.exe"; $etl = "$([IO.Path]::GetTempPath())fscontrol_$PID.etl"
$p = Start-Process $exe $Mode -PassThru -WorkingDirectory $out
try {
  Start-Sleep 3
  & $logman start "fscontrol_$PID" -ets -o $etl -p Microsoft-Windows-DxgKrnl 0x8000001 4 -bs 1024 -nb 32 128 | Out-Null
  if ($LASTEXITCODE) { throw 'Could not start the trace.' }
  Start-Sleep 2; & $logman stop "fscontrol_$PID" -ets | Out-Null
  [void]$p.WaitForExit(9000)
} finally { if (-not $p.HasExited) { $p.Kill() } }
$reader = [Diagnostics.Eventing.Reader.EventLogReader]::new([Diagnostics.Eventing.Reader.EventLogQuery]::new($etl, 'FilePath', '*[System[(EventID=252 or EventID=266)]]'))
$count = @{}; while ($event = $reader.ReadEvent()) { $count[$event.Id]++ }; $reader.Dispose(); Remove-Item $etl
"$Mode`: direct flips $([int]$count[266]), DWM flips $([int]$count[252]) in 2 s; $(if (Test-Path $result) { Get-Content $result })"
