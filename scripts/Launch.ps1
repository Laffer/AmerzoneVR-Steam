param([Parameter(Position=0)][string]$GamePath='', [switch]$CheckOnly)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$modRoot = Split-Path -Parent $PSScriptRoot
try {
    foreach ($name in @('AmerzoneVR.dll','AmerzoneVRLauncher.exe','nvngx_dlss.dll')) {
        if (!(Test-Path -LiteralPath (Join-Path $modRoot $name) -PathType Leaf)) {
            throw "Missing $name. Download the Windows release ZIP and extract the complete folder."
        }
    }
    $game = & (Join-Path $PSScriptRoot 'Setup.ps1') -GamePath $GamePath -PassThru
    if (!$game) { throw 'Game setup did not return a valid game path.' }
    if ($CheckOnly) { Write-Host 'Installation checks passed; the game was not started.'; exit 0 }
    Write-Host 'Starting Amerzone VR. Keep this window open until the game closes.'
    & (Join-Path $modRoot 'AmerzoneVRLauncher.exe') $game (Join-Path $modRoot 'AmerzoneVR.dll') -force-d3d11 -screen-fullscreen 0 -screen-width 1280 -screen-height 720 -logFile (Join-Path $modRoot 'Amerzone-player.log')
    if ($LASTEXITCODE -ne 0) { throw "The VR launcher exited with code $LASTEXITCODE." }
} catch {
    Write-Error $_
    exit 1
}
