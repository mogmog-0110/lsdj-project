"""Generate a max-granular LSDJ assist viewer with tree UI + cell grid."""

from __future__ import annotations
import argparse
import importlib.util
import json
import shutil
import sys
import warnings
from pathlib import Path

warnings.filterwarnings("ignore")

import numpy as np
import librosa


_THIS = Path(__file__).resolve().parent
_spec = importlib.util.spec_from_file_location("lsdj_assist", _THIS / "lsdj_assist.py")
_la = importlib.util.module_from_spec(_spec)
sys.modules["lsdj_assist"] = _la
_spec.loader.exec_module(_la)


# ---------- Stem hierarchy + per-stem analysis type ----------
# parent → children. None means leaf.
TREE = {
    "drums_full": ["kick", "snare", "toms", "hihat", "cymbals"],
    "other": ["harmonic", "percussive"],
}
# Top-level entries (siblings, no "mix" parent). The mix stem itself is a
# regular sibling here — its checkbox toggles its own audio just like any
# other stem, no special root semantics.
TOP_STEMS = ["mix", "vocals", "bass", "guitar", "piano", "other", "drums_full"]

STEM_TYPES: dict[str, str] = {
    "mix":     "mix",      # full audio, no analysis
    "vocals":  "vocals",
    "bass":    "bass",
    "guitar":  "harmony",
    "piano":   "harmony",
    "other":   "harmony",
    "harmonic":   "harmony",
    "percussive": "harmony",
    "drums_full": "drums",
    "kick":    "drumhit",
    "snare":   "drumhit",
    "toms":    "drumhit",
    "hihat":   "drumhit",
    "cymbals": "drumhit",
}

LANE_COLOR = {
    "mix":     "#ffffff",
    "vocals":  "#4fc3f7",
    "bass":    "#81c784",
    "piano":   "#ffb74d",
    "guitar":  "#aed581",
    "other":   "#ce93d8",
    "harmonic":   "#ba68c8",
    "percussive": "#f48fb1",
    "drums_full": "#ff8a65",
    "kick":    "#f06292",
    "snare":   "#ba68c8",
    "toms":    "#9575cd",
    "hihat":   "#7986cb",
    "cymbals": "#4dd0e1",
}

# Suggested LSDJ channel assignment per stem.
# PU1 = lead/melody pulse (12.5%), PU2 = harmony pulse (50%),
# WAV = waveform (used for bass / pads here), NOI = noise / kit drums.
LSDJ_CHANNEL_OF_STEM: dict[str, str | None] = {
    "mix":        None,
    "vocals":     "PU1",
    "bass":       "WAV",
    "guitar":     "PU2",
    "piano":      "PU2",
    "other":      "PU2",
    "harmonic":   "PU2",
    "percussive": "NOI",
    "drums_full": "NOI",
    "kick":       "NOI",
    "snare":      "NOI",
    "toms":       "NOI",
    "hihat":      "NOI",
    "cymbals":    "NOI",
}


# ---------- Cell-snap / phrase grouping (LSDJ phrase-view helpers) ----------

def _cell_label(stem_type: str, note: dict, stem_name: str) -> str:
    """Per-cell text shown in the phrase view (LSDJ-style 3-char wide)."""
    if stem_type == "drums":
        # drums_full: lsdj is "kick"/"snare"/"hihat" → first letter K/S/H.
        lsdj = (note.get("lsdj") or "?").strip()
        return lsdj[:1].upper()
    if stem_type == "drumhit":
        # kick.wav, snare.wav etc. → first letter of stem name.
        return stem_name[:1].upper()
    lsdj = note.get("lsdj") or "??"
    return lsdj.strip()


def cell_snap_bar(stem: dict, bar_start: float, bar_end: float, qDiv: int) -> list[str]:
    """Return qDiv cell labels for one bar.

    Each cell is the *onset* note that lands on that cell (nearest-neighbor
    quantization). For polyphonic harmony stems, the lowest-pitch onset wins
    (that's typically the bass-most note of a chord, easiest to hear)."""
    notes = stem.get("notes") or []
    stem_type = stem.get("type") or ""
    stem_name = stem.get("name") or ""
    bar_dur = bar_end - bar_start
    if bar_dur <= 0:
        return ["."] * qDiv
    cell_dur = bar_dur / qDiv
    cells: list[list[dict]] = [[] for _ in range(qDiv)]
    for n in notes:
        if n["end"] <= bar_start or n["start"] >= bar_end:
            continue
        rel_start = n["start"] - bar_start
        idx = int(rel_start / cell_dur + 0.5)
        if idx < 0 or idx >= qDiv:
            continue
        cells[idx].append(n)
    out: list[str] = []
    for cn in cells:
        if not cn:
            out.append("."); continue
        if stem_type in ("drums", "drumhit"):
            note = cn[0]
        else:
            note = min(cn, key=lambda x: x.get("midi", 0))
        out.append(_cell_label(stem_type, note, stem_name))
    return out


def group_phrases(per_bar_cells: list[list[str]]) -> tuple[list[dict], list[str]]:
    """Hash each bar's cell tuple to detect repeats.

    Returns (groups, bar_to_id) where groups[i] = {id: 'P00', bars: [...], cells: [...]}.
    """
    seen: dict[tuple, str] = {}
    groups: list[dict] = []
    bar_to_id: list[str] = []
    next_idx = 0
    for bar_idx, cells in enumerate(per_bar_cells):
        key = tuple(cells)
        if key not in seen:
            pid = f"P{next_idx:02d}"
            next_idx += 1
            seen[key] = pid
            groups.append({"id": pid, "bars": [], "cells": list(cells)})
        pid = seen[key]
        bar_to_id.append(pid)
        for g in groups:
            if g["id"] == pid:
                g["bars"].append(bar_idx)
                break
    return groups, bar_to_id


def compute_phrases(stems_data: list[dict], bar_times: list[float]) -> dict:
    """Pre-compute cells_per_bar + phrase repeat groups for qDiv 16 and 32."""
    bars = list(zip(bar_times[:-1], bar_times[1:]))
    out: dict = {}
    for q in (16, 32):
        out[str(q)] = {}
        for s in stems_data:
            cpb = [cell_snap_bar(s, bs, be, q) for (bs, be) in bars]
            groups, bar_to_id = group_phrases(cpb)
            out[str(q)][s["name"]] = {
                "cells_per_bar": cpb,
                "groups": groups,
                "bar_to_id": bar_to_id,
            }
    return out


def _drum_hit_pitch(y, sr, onset_t, window_s=0.06):
    """Dominant frequency at a drum onset → MIDI pitch (LSDJ NOI/kit cell-tune).

    Uses spectral centroid in the 80–4000 Hz band over a short post-onset window.
    Centroid (energy-weighted mean freq) is more stable than peak-pick for noise-y
    drum hits — gives a perceptually sensible pitch even for snares/cymbals.
    """
    start = int(onset_t * sr)
    end = min(start + int(window_s * sr), len(y))
    seg = y[start:end]
    if len(seg) < 128:
        return 60
    seg = seg * np.hanning(len(seg))
    spec = np.abs(np.fft.rfft(seg, n=2048))
    freqs = np.fft.rfftfreq(2048, d=1.0 / sr)
    mask = (freqs >= 80) & (freqs <= 4000)
    if not mask.any() or spec[mask].sum() < 1e-6:
        return 60
    centroid = float((freqs[mask] * spec[mask]).sum() / spec[mask].sum())
    if centroid <= 0:
        return 60
    midi = int(round(69 + 12 * np.log2(centroid / 440.0)))
    return max(0, min(127, midi))


def estimate_pitch_pyin_relaxed(y, sr, fmin, fmax, *, min_voiced_prob=0.3):
    """pyin with a lower voicing threshold than the default 0.5.
    Bass and other monophonic-but-quiet sources are often dropped by 0.5."""
    f0, voiced, voiced_prob = librosa.pyin(y, fmin=fmin, fmax=fmax, sr=sr, fill_na=np.nan)
    times = librosa.times_like(f0, sr=sr)
    out = []
    for i in range(len(f0)):
        if voiced[i] and not np.isnan(f0[i]) and voiced_prob[i] > min_voiced_prob:
            midi = int(round(69 + 12 * np.log2(f0[i] / 440)))
            out.append({"t": float(times[i]), "midi": midi,
                        "lsdj": _la.lsdj_note_name(midi),
                        "f0": float(f0[i]), "conf": float(voiced_prob[i])})
    return out


def estimate_polyphonic_notes(y, sr, *, min_midi=36, max_midi=84,
                              hop_length=512, db_cutoff=-40.0,
                              top_k=4, min_dur=0.08):
    """CQT-based polyphonic note detector for harmony stems (piano/guitar/other).

    Per frame: take the top_k loudest pitches that are also above db_cutoff
    (relative to the frame's max). Then merge consecutive frames where the same
    pitch is active into note events. Drops anything shorter than min_dur to
    suppress the harmonic "shimmer" that CQT picks up.
    """
    n_bins = max_midi - min_midi
    fmin = librosa.midi_to_hz(min_midi)
    C = np.abs(librosa.cqt(y, sr=sr, fmin=fmin, n_bins=n_bins,
                           bins_per_octave=12, hop_length=hop_length))
    times = librosa.times_like(C[0], sr=sr, hop_length=hop_length)
    if C.size == 0:
        return []
    C_db = librosa.amplitude_to_db(C, ref=np.max)
    # active[p, i] = pitch p is loud at frame i AND in top-k for that frame
    n_frames = C_db.shape[1]
    active = np.zeros_like(C_db, dtype=bool)
    for i in range(n_frames):
        col = C_db[:, i]
        # top-k indices
        if top_k < n_bins:
            idx = np.argpartition(col, -top_k)[-top_k:]
        else:
            idx = np.arange(n_bins)
        for p in idx:
            if col[p] >= db_cutoff:
                active[p, i] = True
    # Merge consecutive True frames per pitch into note events.
    notes = []
    for p in range(n_bins):
        midi = min_midi + p
        i = 0
        while i < n_frames:
            if not active[p, i]:
                i += 1; continue
            j = i
            while j < n_frames and active[p, j]:
                j += 1
            start = float(times[i])
            end = float(times[j - 1] + (times[1] - times[0] if len(times) > 1 else 0.02))
            if (end - start) >= min_dur:
                notes.append({"start": start, "end": end, "midi": int(midi),
                              "lsdj": _la.lsdj_note_name(int(midi))})
            i = j
    notes.sort(key=lambda n: (n["start"], n["midi"]))
    return notes


def analyze_one(path: Path, stem_type: str, sr: int, bar_times: list[float]) -> dict:
    print(f"  {path.name} ({stem_type})...", file=sys.stderr)
    y, _ = librosa.load(str(path), sr=sr, mono=True)
    onset_times = [float(t) for t in librosa.onset.onset_detect(y=y, sr=sr, units="time")]

    pitch, notes, chords = [], [], []

    if stem_type == "vocals":
        pitch = _la.estimate_pitch_pyin(y, sr, 80.0, 1100.0)
        notes = _la.segment_notes(pitch)
    elif stem_type == "bass":
        # Wider range + lower voicing threshold; bass pyin confidence is often <0.5.
        pitch = estimate_pitch_pyin_relaxed(y, sr, 40.0, 500.0, min_voiced_prob=0.25)
        notes = _la.segment_notes(pitch, min_dur=0.05)

    if stem_type in ("vocals", "bass", "harmony"):
        chords = _la.estimate_chord_per_bar(y, sr, bar_times, _la.build_chord_templates())

    if stem_type == "harmony":
        # Polyphonic CQT note detection — gives the user something more granular
        # than just one chord-per-bar to read off when transcribing.
        notes = estimate_polyphonic_notes(y, sr)

    if stem_type == "drums":
        for t in onset_times:
            midi = _la.classify_drum_hit(y, sr, t)
            notes.append({"start": t, "end": t + 0.06, "midi": midi,
                          "lsdj": _la.DRUM_LABELS.get(midi, "?"), "is_drum": True})
    elif stem_type == "drumhit":
        for t in onset_times:
            midi = _drum_hit_pitch(y, sr, t)
            notes.append({"start": t, "end": t + 0.05, "midi": midi,
                          "lsdj": _la.lsdj_note_name(midi) or path.stem, "is_drum": True})

    return {
        "name": path.stem,
        "type": stem_type,
        "audio": path.name,
        "onsets": onset_times,
        "pitch": pitch,
        "notes": notes,
        "chords": chords,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mix", required=True)
    ap.add_argument("--stems", required=True)
    ap.add_argument("--drums", default=None)
    ap.add_argument("--out", required=True)
    ap.add_argument("--bpm", type=float, default=None)
    ap.add_argument("--sr", type=int, default=22050)
    args = ap.parse_args()

    out = Path(args.out); out.mkdir(parents=True, exist_ok=True)
    mix = Path(args.mix); shutil.copy(mix, out / "mix.wav")

    # Copy stems we need.
    import soundfile as sf
    stems_dir = Path(args.stems)
    have_drums_full = False
    avail: list[tuple[Path, str]] = []
    for name in ("vocals", "bass", "guitar", "piano", "other"):
        src = stems_dir / f"{name}.wav"
        if not src.exists(): continue
        shutil.copy(src, out / src.name)
        avail.append((out / src.name, STEM_TYPES[name]))
    # HPSS-split "other" into harmonic (pads/synths) and percussive (FX/transients).
    other_src = stems_dir / "other.wav"
    if other_src.exists():
        print("hpss-splitting other...", file=sys.stderr)
        y_other, sr_other = sf.read(str(other_src), always_2d=True)
        # librosa.effects.hpss is mono; do it per-channel.
        h_chans, p_chans = [], []
        for ch in range(y_other.shape[1]):
            h, p = librosa.effects.hpss(y_other[:, ch].astype(np.float32))
            h_chans.append(h); p_chans.append(p)
        y_har = np.stack(h_chans, axis=1)
        y_per = np.stack(p_chans, axis=1)
        sf.write(str(out / "harmonic.wav"), y_har, sr_other)
        sf.write(str(out / "percussive.wav"), y_per, sr_other)
        avail.append((out / "harmonic.wav", "harmony"))
        avail.append((out / "percussive.wav", "harmony"))
    # drums_full = htdemucs_6s drums (parent of optional per-piece sub-stems).
    drums_src = stems_dir / "drums.wav"
    if drums_src.exists():
        shutil.copy(drums_src, out / "drums_full.wav")
        avail.append((out / "drums_full.wav", "drums"))
        have_drums_full = True

    if args.drums:
        drums_dir = Path(args.drums)
        for sub in ("kick", "snare", "toms", "hihat", "cymbals"):
            src = drums_dir / sub / "source.wav"
            if not src.exists(): continue
            shutil.copy(src, out / f"{sub}.wav")
            avail.append((out / f"{sub}.wav", "drumhit"))

    print("loading mix for tempo...", file=sys.stderr)
    y_mix, _ = librosa.load(str(mix), sr=args.sr, mono=True)
    duration = float(len(y_mix) / args.sr)
    if args.bpm:
        tempo = float(args.bpm)
        beat_times = [float(t) for t in np.arange(0, duration, 60.0 / tempo)]
    else:
        tempo, bts = librosa.beat.beat_track(y=y_mix, sr=args.sr, units="time")
        tempo = float(np.asarray(tempo).reshape(-1)[0])
        beat_times = [float(t) for t in bts]
    bar_times = beat_times[::4]
    if not bar_times or bar_times[-1] < duration:
        bar_times.append(float(duration))
    print(f"  {tempo:.1f} BPM, {len(bar_times)-1} bars", file=sys.stderr)

    print("analyzing stems...", file=sys.stderr)
    stems_data = []
    for path, stem_type in avail:
        stems_data.append(analyze_one(path, stem_type, args.sr, bar_times))

    print("computing phrase view (cell-snap + repeat detection)...", file=sys.stderr)
    phrases = compute_phrases(stems_data, bar_times)
    channels = {s["name"]: LSDJ_CHANNEL_OF_STEM.get(s["name"]) for s in stems_data}

    data = {
        "title": mix.stem,
        "mix_audio": "mix.wav",
        "drums_audio": "drums_full.wav" if have_drums_full else None,
        "duration": duration,
        "tempo": tempo,
        "beats": beat_times,
        "bars": [{"index": i, "start": bar_times[i], "end": bar_times[i + 1]}
                 for i in range(len(bar_times) - 1)],
        "stems": stems_data,
        "tree": TREE,
        "top_stems": TOP_STEMS,
        "lane_color": LANE_COLOR,
        "channels": channels,
        "phrases": phrases,
    }
    (out / "analysis.json").write_text(json.dumps(data), encoding="utf-8")

    print(f"\nwrote max-granular pack to {out}/", file=sys.stderr)
    print(f"  view via:  python pipeline/serve_assist.py --song {mix.parent.parent.name}",
          file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
