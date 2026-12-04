# Builds the playable release: the game folder from the CD image plus our dinput.dll, settings and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 [-Src "path\to\Sierra Pro Pilot.nrg"] [-Cd2 CD2.iso]
# Writes dist\Pro Pilot\ and dist\ProPilot-Revived.zip. Needs Python 3, 7-Zip and Visual Studio 2022 (C++).
# Left out, the CD images in the project folder are found by tools\build.py.
param([string]$Src = "", [string]$Cd2 = "")
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Pro Pilot"
$zip = Join-Path $dist "ProPilot-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
$srcArgs = @()
if ($Src) { $srcArgs += "--src", $Src }
if ($Cd2) { $srcArgs += "--cd2", $Cd2 }
python (Join-Path $root "tools\build.py") @srcArgs --out $game
if ($LASTEXITCODE) { throw "tools\build.py failed" }

$flight = Join-Path $game "Flight"
Copy-Item (Join-Path $root "wrapper\build\out\Release\dinput.dll") $flight
Copy-Item (Join-Path $root "wrapper\ProPilotRevived.ini") $flight
Copy-Item (Join-Path $root "docs\README-Revived.txt") $game

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"
