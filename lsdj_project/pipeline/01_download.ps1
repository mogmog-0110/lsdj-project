# Step 1 — Fetch audio from a URL into work/<SongId>/audio/source.wav.
#
# Backed by yt-dlp, which handles any URL it understands. If you already have
# a local audio file, skip this step and place the .wav under that path yourself.
#
# Usage:
#   .\pipeline\01_download.ps1 -Url '<audio-url>' -SongId 'mysong'
#
# Output:
#   work/<SongId>/audio/source.wav    (16-bit PCM, lossless)

param(
    [Parameter(Mandatory=$true)][string]$Url,
    [Parameter(Mandatory=$true)][string]$SongId
)

$ErrorActionPreference = 'Stop'
$ScriptRoot = Split-Path -Parent $PSCommandPath
$ProjectRoot = Split-Path -Parent $ScriptRoot
$WorkDir = Join-Path $ProjectRoot "work\$SongId\audio"
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null

# Extract best-quality audio to wav (Demucs accepts wav/flac/mp3, wav is lossless).
yt-dlp `
    --extract-audio `
    --audio-format wav `
    --audio-quality 0 `
    --output "$WorkDir\source.%(ext)s" `
    $Url

if ($LASTEXITCODE -ne 0) { throw "yt-dlp failed (exit $LASTEXITCODE)" }
Write-Host "OK  $WorkDir\source.wav"
