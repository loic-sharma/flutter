# Runs a built demo with DirectComposition on, ignoring settings left over from
# other runs. Pass -Url to load a site in the web view.
param([ValidateSet('input', 'sync', 'resize', 'mutators')][string]$Demo = 'input', [string]$Url = '')
$psi = [Diagnostics.ProcessStartInfo]::new("$(Split-Path $PSScriptRoot)/build/demos/$Demo/platform_views_demo.exe")
$psi.UseShellExecute = $false
foreach ($name in @($psi.Environment.Keys)) { if ($name -match '^(SYNC_|WV_|DEMO_|PERF_|COST_|FLUTTER_ENGINE_SWITCH)') { [void]$psi.Environment.Remove($name) } }
$psi.Environment['FLUTTER_ENGINE_SWITCHES'] = '1'
$psi.Environment['FLUTTER_ENGINE_SWITCH_1'] = 'enable-direct-composition'
$psi.Environment['SYNC_MANUAL'] = '1'
if ($Url) { $psi.Environment['WV_URL'] = $Url }
[void][Diagnostics.Process]::Start($psi)
