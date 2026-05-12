# Step 1 — Download audio from a URL using yt-dlp.
#
# Usage:
#   .\pipeline\01_download.ps1 -Url 'https://www.youtube.com/watch?v=...' -SongId 'innocent-blue'
#
# Output:
#   work/<SongId>/audio/source.<ext>  (best audio, no re-encode)
#   work/<SongId>/audio/source.wav    (16-bit PCM for downstream tools)

param(
    [Parameter(Mandatory=$true)][string]$Url,
    [Parameter(Mandatory=$true)][string]$SongId
)

$ErrorActionPreference = 'Stop'
$ScriptRoot = Split-Path -Parent $PSCommandPath
$ProjectRoot = Split-Path -Parent $ScriptRoot
$WorkDir = Join-Path $ProjectRoot "work\$SongId\audio"
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null

# Best audio, extracted to wav (Demucs accepts wav/flac/mp3 but wav is lossless).
yt-dlp `
    --extract-audio `
    --audio-format wav `
    --audio-quality 0 `
    --output "$WorkDir\source.%(ext)s" `
    $Url

if ($LASTEXITCODE -ne 0) { throw "yt-dlp failed (exit $LASTEXITCODE)" }
Write-Host "OK  $WorkDir\source.wav"
