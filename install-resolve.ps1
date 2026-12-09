# Installs LZ Transition Designer for DaVinci Resolve on Windows.
# Run from the unpacked release folder: powershell -ExecutionPolicy Bypass -File install-resolve.ps1
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$support = Join-Path $env:APPDATA "LZ\TransitionDesigner"
$scripts = Join-Path $env:APPDATA "Blackmagic Design\DaVinci Resolve\Support\Fusion\Scripts\Utility"
New-Item -ItemType Directory -Force -Path $support, $scripts | Out-Null
$cli = @("$here\lz_transition.exe", "$here\build-dsp\Release\lz_transition.exe", "$here\build\Release\lz_transition.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $cli) { throw "lz_transition.exe nicht gefunden" }
Copy-Item $cli (Join-Path $support "lz_transition.exe") -Force
Copy-Item (Join-Path $here "resolve\LZ Transition Designer.py") $scripts -Force
$vst = @("$here\VST3", "$here\build\LZTransitionDesigner_artefacts\Release\VST3") | Where-Object { Test-Path $_ } | Select-Object -First 1
if ($vst) {
  try { Copy-Item "$vst\*" "$env:CommonProgramFiles\VST3" -Recurse -Force; Write-Host "VST3 installiert" }
  catch { Write-Host "VST3 braucht Admin-Rechte: Ordner $vst nach $env:CommonProgramFiles\VST3 kopieren" }
}
if (-not (Get-Command ffmpeg -ErrorAction SilentlyContinue)) { Write-Host "Hinweis: ffmpeg fehlt - winget install Gyan.FFmpeg" }
Write-Host "Fertig. In Resolve: Workspace > Scripts > LZ Transition Designer"
