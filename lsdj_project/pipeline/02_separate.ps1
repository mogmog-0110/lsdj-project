# Step 2 — Stem separation with Demucs (htdemucs_ft, GPU).
#
# Usage:
#   .\pipeline\02_separate.ps1 -SongId 'innocent-blue'
#
# Input:  work/<SongId>/audio/source.wav
# Output: work/<SongId>/stems/{vocals,drums,bass,other}.wav

param(
    [Parameter(Mandatory=$true)][string]$SongId,
    [string]$Model = 'htdemucs_ft',
    [string]$Device = 'cuda:0'
)

$ErrorActionPreference = 'Stop'
$ScriptRoot = Split-Path -Parent $PSCommandPath
$ProjectRoot = Split-Path -Parent $ScriptRoot
$Source = Join-Path $ProjectRoot "work\$SongId\audio\source.wav"
$OutRoot = Join-Path $ProjectRoot "work\$SongId\stems_raw"
$Final = Join-Path $ProjectRoot "work\$SongId\stems"

if (-not (Test-Path $Source)) { throw "Source missing: $Source (run 01_download.ps1 first)" }
New-Item -ItemType Directory -Force -Path $OutRoot,$Final | Out-Null

# Demucs writes to <out>/<model>/<basename>/{vocals,drums,bass,other}.wav
python -m demucs `
    -n $Model `
    -d $Device `
    -o $OutRoot `
    $Source

if ($LASTEXITCODE -ne 0) { throw "Demucs failed (exit $LASTEXITCODE)" }

# Flatten into work/<SongId>/stems/
$Nested = Join-Path $OutRoot "$Model\source"
Copy-Item -Force "$Nested\*.wav" $Final
Write-Host "OK  $Final"
