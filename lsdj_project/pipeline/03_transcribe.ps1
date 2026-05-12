# Step 3 — Audio → MIDI per stem using basic-pitch.
#
# Usage:
#   .\pipeline\03_transcribe.ps1 -SongId 'innocent-blue'
#
# Input:  work/<SongId>/stems/{vocals,bass,other}.wav  (drums skipped — basic-pitch is pitched-only)
# Output: work/<SongId>/midi/{vocals,bass,other}.mid

param(
    [Parameter(Mandatory=$true)][string]$SongId
)

$ErrorActionPreference = 'Stop'
$ScriptRoot = Split-Path -Parent $PSCommandPath
$ProjectRoot = Split-Path -Parent $ScriptRoot
$StemDir = Join-Path $ProjectRoot "work\$SongId\stems"
$MidiDir = Join-Path $ProjectRoot "work\$SongId\midi"
New-Item -ItemType Directory -Force -Path $MidiDir | Out-Null

# basic-pitch: drums stem is unpitched, so we transcribe vocals/bass/other only.
# Drums must be transcribed separately by ear into LSDJ NOI / PU2.
$Stems = @('vocals','bass','other')

foreach ($stem in $Stems) {
    $wav = Join-Path $StemDir "$stem.wav"
    if (-not (Test-Path $wav)) {
        Write-Warning "Missing stem: $wav (skip)"
        continue
    }
    Write-Host "transcribe $stem"
    basic-pitch $MidiDir $wav --save-midi --no-sonify-midi
    if ($LASTEXITCODE -ne 0) { throw "basic-pitch failed on $stem (exit $LASTEXITCODE)" }
    # basic-pitch writes <stem>_basic_pitch.mid — rename for clarity.
    Move-Item -Force (Join-Path $MidiDir "${stem}_basic_pitch.mid") (Join-Path $MidiDir "$stem.mid")
}

Write-Host "OK  $MidiDir"
