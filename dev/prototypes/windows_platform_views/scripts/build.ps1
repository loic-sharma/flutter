# Builds one demo with the local engine and copies it to build/demos/<Demo>.
param([Parameter(Mandatory)][ValidateSet('input', 'sync', 'resize', 'cost', 'mutators')][string]$Demo)
$ErrorActionPreference = 'Stop'
$app = Split-Path $PSScriptRoot
$root = (Resolve-Path "$app/../../..").Path
Push-Location $app
try {
  & "$root/bin/flutter.bat" build windows --debug -t "lib/$Demo.dart" --local-engine-src-path "$root/engine/src" --local-engine host_debug_unopt --local-engine-host host_debug_unopt
  if ($LASTEXITCODE) { throw 'The build failed.' }
  $out = "$app/build/demos/$Demo"
  New-Item -ItemType Directory -Force $out | Out-Null
  Copy-Item "$app/build/windows/x64/runner/Debug/*" $out -Recurse -Force
  "Built $out/platform_views_demo.exe"
} finally { Pop-Location }
