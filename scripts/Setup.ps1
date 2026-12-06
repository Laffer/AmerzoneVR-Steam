param([Parameter(Position=0)][string]$GamePath='', [switch]$PassThru)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$modRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'Runtime.ps1')

try {
    $cache = Join-Path $modRoot 'GamePath.txt'
    if (!$GamePath -and (Test-Path -LiteralPath $cache -PathType Leaf)) {
        $GamePath = (Get-Content -LiteralPath $cache -Raw -Encoding UTF8).Trim()
    }
    if (!$GamePath) {
        foreach ($candidate in @((Join-Path $modRoot 'Amerzone.exe'),(Join-Path (Split-Path -Parent $modRoot) 'Amerzone.exe'))) {
            if (Test-Path -LiteralPath $candidate -PathType Leaf) { $GamePath=$candidate; break }
        }
    }
    if (!$GamePath) { $GamePath = Read-Host 'Enter the path to Amerzone.exe (or its game folder)' }
    $GamePath = $GamePath.Trim().Trim([char]34)
    if (Test-Path -LiteralPath $GamePath -PathType Container) { $GamePath=Join-Path $GamePath 'Amerzone.exe' }
    if (!(Test-Path -LiteralPath $GamePath -PathType Leaf)) { throw 'Amerzone.exe was not found at that path.' }
    $game = (Resolve-Path -LiteralPath $GamePath).ProviderPath
    if ([IO.Path]::GetFileName($game) -ine 'Amerzone.exe') { throw 'Select Amerzone.exe from the supported game installation.' }
    Write-Host 'Checking the game and preparing free-walking support...'
    $python = Initialize-WalkingRuntime -ModRoot $modRoot
    & $python -B (Join-Path $PSScriptRoot 'prepare_walking.py') --game $game --output $modRoot | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Walking setup did not complete. Correct the reported problem and run setup again; completed chapters are retained.' }
    $ini = Join-Path $modRoot 'AmerzoneVR.ini'
    if (!(Test-Path -LiteralPath $ini -PathType Leaf)) {
        Copy-Item -LiteralPath (Join-Path $modRoot 'AmerzoneVR.default.ini') -Destination $ini
    }
    $game | Set-Content -LiteralPath $cache -Encoding UTF8
    Write-Host 'Amerzone VR is ready.'
    if ($PassThru) { return $game }
} catch {
    Write-Error $_
    exit 1
}
