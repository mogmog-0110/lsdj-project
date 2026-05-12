"""Generate an LSDJ manual-input assist pack from a stem WAV.

Output (self-contained directory; no server needed):
  - assist.html       interactive viewer (open in browser)
  - <name>.wav        copy of input audio for playback
  - notes.txt         human-readable note list (LSDJ format, per bar/cell)
  - chords.txt        estimated chord progression per bar
  - pitch_trace.png   static glance reference
  - analysis.json     raw data (used by the HTML)

Usage:
    python pipeline/lsdj_assist.py vocals.wav out/assist_vocals/ \\
        --type vocals [--bpm 130] [--quantize 16]
    python pipeline/lsdj_assist.py bass.wav   out/assist_bass/   --type bass
    python pipeline/lsdj_assist.py other.wav  out/assist_other/  --type harmony
"""

from __future__ import annotations
import argparse
import json
import shutil
import sys
from pathlib import Path

import numpy as np
import librosa
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


LSDJ_PITCH_NAMES = ["C ", "C#", "D ", "D#", "E ", "F ", "F#", "G ", "G#", "A ", "A#", "B "]
LSDJ_OCT = "0123456789ABCDEF"
LOWEST_LSDJ_MIDI = 36   # C2 in scientific = LSDJ "C 3"


def lsdj_note_name(midi: int) -> str | None:
    if midi < LOWEST_LSDJ_MIDI:
        return None
    rel = midi - LOWEST_LSDJ_MIDI
    octave = 3 + rel // 12
    if octave > 15:
        return None
    return f"{LSDJ_PITCH_NAMES[rel % 12]}{LSDJ_OCT[octave]}"


def midi_to_pretty(midi: int) -> str:
    pc = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    return f"{pc[midi % 12]}{(midi // 12) - 1}"


def build_chord_templates() -> dict[str, np.ndarray]:
    """24 chord templates: 12 major + 12 minor (chroma vectors)."""
    pc = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
    out: dict[str, np.ndarray] = {}
    for root in range(12):
        major = np.zeros(12); major[root] = 1; major[(root + 4) % 12] = 1; major[(root + 7) % 12] = 1
        out[f"{pc[root]}"] = major
        minor = np.zeros(12); minor[root] = 1; minor[(root + 3) % 12] = 1; minor[(root + 7) % 12] = 1
        out[f"{pc[root]}m"] = minor
    return out


def estimate_chord_per_bar(y, sr, bar_times, templates):
    chroma = librosa.feature.chroma_cqt(y=y, sr=sr)
    times = librosa.times_like(chroma[0], sr=sr)
    out = []
    for i in range(len(bar_times) - 1):
        s, e = bar_times[i], bar_times[i + 1]
        mask = (times >= s) & (times < e)
        if not mask.any():
            out.append(None); continue
        avg = chroma[:, mask].mean(axis=1)
        n = np.linalg.norm(avg) + 1e-9
        avg = avg / n
        best, best_score = None, -1.0
        for name, tpl in templates.items():
            tn = tpl / np.linalg.norm(tpl)
            sc = float(np.dot(avg, tn))
            if sc > best_score:
                best_score, best = sc, name
        out.append({"bar": i, "label": best, "score": best_score,
                    "start": float(s), "end": float(e)})
    return out


# Drum classification by spectral bands (kick/snare/hihat).
PITCH_KICK, PITCH_SNARE, PITCH_HIHAT = 36, 38, 42
DRUM_LABELS = {PITCH_KICK: "kick", PITCH_SNARE: "snare", PITCH_HIHAT: "hihat"}


def classify_drum_hit(y, sr, onset_t, window_s=0.08):
    start = int(onset_t * sr)
    end = min(start + int(window_s * sr), len(y))
    seg = y[start:end]
    if len(seg) < 128:
        return PITCH_SNARE
    seg = seg * np.hanning(len(seg))
    spec = np.abs(np.fft.rfft(seg, n=1024))
    freqs = np.fft.rfftfreq(1024, d=1.0 / sr)
    low = spec[freqs < 200].sum()
    mid = spec[(freqs >= 200) & (freqs < 2000)].sum()
    hi = spec[freqs >= 2000].sum()
    total = low + mid + hi + 1e-9
    rl, rh = low / total, hi / total
    if rl > 0.55: return PITCH_KICK
    if rh > 0.45: return PITCH_HIHAT
    return PITCH_SNARE


def estimate_pitch_pyin(y, sr, fmin, fmax):
    f0, voiced, voiced_prob = librosa.pyin(
        y, fmin=fmin, fmax=fmax, sr=sr, fill_na=np.nan)
    times = librosa.times_like(f0, sr=sr)
    out = []
    for i in range(len(f0)):
        if voiced[i] and not np.isnan(f0[i]) and voiced_prob[i] > 0.5:
            midi = int(round(69 + 12 * np.log2(f0[i] / 440)))
            out.append({"t": float(times[i]), "midi": midi,
                        "lsdj": lsdj_note_name(midi),
                        "f0": float(f0[i]), "conf": float(voiced_prob[i])})
    return out


def segment_notes(pitch_data, min_dur=0.06):
    notes = []
    cur_midi, cur_start = None, None
    last_t = 0.0
    for p in pitch_data:
        if p["midi"] != cur_midi:
            if cur_midi is not None and last_t > cur_start:
                notes.append({"start": cur_start, "end": last_t,
                              "midi": cur_midi, "lsdj": lsdj_note_name(cur_midi)})
            cur_midi, cur_start = p["midi"], p["t"]
        last_t = p["t"]
    if cur_midi is not None and last_t > cur_start:
        notes.append({"start": cur_start, "end": last_t,
                      "midi": cur_midi, "lsdj": lsdj_note_name(cur_midi)})
    return [n for n in notes if (n["end"] - n["start"]) >= min_dur]


def render_pitch_png(analysis, path):
    fig, ax = plt.subplots(figsize=(20, 6))
    if analysis["pitch"]:
        ts = [p["t"] for p in analysis["pitch"]]
        ms = [p["midi"] for p in analysis["pitch"]]
        ax.scatter(ts, ms, s=2, c="#1f77b4", alpha=0.6, label="pitch")
    # Bar lines
    for b in analysis["bars"]:
        ax.axvline(b["start"], color="#bbb", linewidth=0.6, alpha=0.6)
    # Beat lines
    for t in analysis["beats"]:
        ax.axvline(t, color="#999", linewidth=0.3, alpha=0.3)
    # Onset markers
    for t in analysis["onsets"]:
        ax.axvline(t, color="#e74c3c", linewidth=0.4, alpha=0.4, linestyle="--")
    if analysis["pitch"]:
        ms_arr = [p["midi"] for p in analysis["pitch"]]
        lo, hi = min(ms_arr) - 2, max(ms_arr) + 2
        ax.set_ylim(lo, hi)
        cs = [m for m in range(lo, hi + 1) if m % 12 == 0]
        ax.set_yticks(cs)
        ax.set_yticklabels([midi_to_pretty(m) for m in cs])
    ax.set_xlabel("Time (s)")
    ax.set_ylabel("Pitch")
    ax.set_title(f"{analysis['filename']} — tempo {analysis['tempo']:.1f} BPM")
    ax.grid(True, alpha=0.2)
    fig.tight_layout()
    fig.savefig(path, dpi=100)
    plt.close(fig)


HTML_TEMPLATE = r"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>LSDJ Assist — __TITLE__</title>
<style>
:root { color-scheme: dark; }
* { box-sizing: border-box; }
body { margin: 0; font-family: ui-monospace, "Cascadia Code", Consolas, monospace;
       background: #1a1a1c; color: #e0e0e3; font-size: 13px; }
header { padding: 10px 14px; background: #0e0e10; border-bottom: 1px solid #333; }
header h1 { margin: 0; font-size: 16px; font-weight: 600; }
.info { display: flex; gap: 18px; padding: 8px 14px; background: #232327;
        border-bottom: 1px solid #333; }
.info span.k { color: #888; margin-right: 4px; }
.info span.v { color: #fff; }
.controls { padding: 10px 14px; background: #232327; border-bottom: 1px solid #333;
            display: flex; gap: 12px; align-items: center; flex-wrap: wrap; }
audio { flex: 1; min-width: 280px; height: 32px; }
button { background: #2d2d33; border: 1px solid #444; color: #ddd;
         padding: 4px 10px; cursor: pointer; border-radius: 3px; font-family: inherit; }
button:hover { background: #3a3a42; }
button.active { background: #4caf50; border-color: #4caf50; color: #fff; }
input[type=range] { width: 120px; }
.scroller { overflow-x: auto; overflow-y: auto; max-height: calc(100vh - 220px);
            background: #0a0a0c; }
svg { display: block; user-select: none; }
.row-c { fill: #fff; font-size: 10px; }
.bar-line { stroke: #555; stroke-width: 1; }
.beat-line { stroke: #333; stroke-width: 1; }
.onset { stroke: #e74c3c; stroke-width: 1; opacity: 0.5; stroke-dasharray: 2,2; }
.semitone-line { stroke: #1e1e22; stroke-width: 1; }
.semitone-c { stroke: #2a2a30; stroke-width: 1; }
.pitch-dot { fill: #4fc3f7; opacity: 0.85; }
.note-rect { fill: #4caf50; opacity: 0.4; stroke: #4caf50; stroke-width: 1; }
.cursor { stroke: #ffeb3b; stroke-width: 2; pointer-events: none; }
.bar-label { fill: #999; font-size: 10px; }
.chord-label { fill: #ce93d8; font-size: 11px; font-weight: 600; }
.note-label { fill: #fff; font-size: 9px; opacity: 0.8; pointer-events: none; }
.legend { padding: 8px 14px; background: #1a1a1c; color: #888; font-size: 11px; }
.legend span { margin-right: 16px; }
.legend .swatch { display: inline-block; width: 10px; height: 10px;
                  margin-right: 4px; vertical-align: middle; }
.loop-region { fill: #ffeb3b; opacity: 0.12; pointer-events: none; }
</style>
</head>
<body>
<header>
  <h1>LSDJ Assist — __TITLE__</h1>
</header>
<div class="info">
  <div><span class="k">tempo</span><span class="v" id="i_tempo">—</span> BPM</div>
  <div><span class="k">pos</span><span class="v" id="i_pos">0.00</span>s</div>
  <div><span class="k">bar</span><span class="v" id="i_bar">—</span></div>
  <div><span class="k">cell</span><span class="v" id="i_cell">—</span></div>
  <div><span class="k">pitch</span><span class="v" id="i_pitch">—</span></div>
  <div><span class="k">LSDJ</span><span class="v" id="i_lsdj">—</span></div>
  <div><span class="k">chord</span><span class="v" id="i_chord">—</span></div>
</div>
<div class="controls">
  <audio id="audio" controls src="__AUDIO_SRC__"></audio>
  <label>speed <input type="range" id="speed" min="0.25" max="1.5" step="0.05" value="1"></label>
  <span id="speedval">1.00x</span>
  <button id="loop_a">A</button>
  <button id="loop_b">B</button>
  <button id="loop_clear">clear loop</button>
</div>
<div class="legend">
  <span><span class="swatch" style="background:#4fc3f7"></span>detected pitch</span>
  <span><span class="swatch" style="background:#4caf50"></span>note segment</span>
  <span><span class="swatch" style="background:#e74c3c"></span>onset</span>
  <span><span class="swatch" style="background:#555"></span>bar line</span>
  <span><span class="swatch" style="background:#ce93d8"></span>chord</span>
  <span><span class="swatch" style="background:#ffeb3b"></span>loop / cursor</span>
  <span style="float:right; color:#666;">click pitch trace to seek &middot; drag to set loop</span>
</div>
<div class="scroller" id="scroller">
  <svg id="svg"></svg>
</div>

<script id="data" type="application/json">__ANALYSIS_JSON__</script>
<script>
(function () {
  const D = JSON.parse(document.getElementById('data').textContent);
  const audio = document.getElementById('audio');
  const svg = document.getElementById('svg');
  const scroller = document.getElementById('scroller');

  document.getElementById('i_tempo').textContent = D.tempo.toFixed(1);

  // Layout config
  const PX_PER_SEC = 80;
  const PX_PER_SEMI = 12;
  const TOP_PAD = 24, BOT_PAD = 24, LEFT_PAD = 60;

  // Pitch range (clamp to detected ± padding, fallback to vocals range)
  let midis = D.pitch.map(p => p.midi);
  if (midis.length === 0) midis = [60, 72];
  const midiLo = Math.min(...midis) - 2;
  const midiHi = Math.max(...midis) + 2;
  const semitones = midiHi - midiLo + 1;

  const innerH = semitones * PX_PER_SEMI;
  const totalH = TOP_PAD + innerH + BOT_PAD;
  const totalW = LEFT_PAD + D.duration * PX_PER_SEC + 40;
  svg.setAttribute('width', totalW);
  svg.setAttribute('height', totalH);

  function midiToY(m) { return TOP_PAD + (midiHi - m) * PX_PER_SEMI; }
  function timeToX(t) { return LEFT_PAD + t * PX_PER_SEC; }
  function xToTime(x) { return Math.max(0, (x - LEFT_PAD) / PX_PER_SEC); }

  // ----- semitone grid + pitch labels -----
  const ns = "http://www.w3.org/2000/svg";
  function el(tag, attrs, text) {
    const e = document.createElementNS(ns, tag);
    if (attrs) for (const k in attrs) e.setAttribute(k, attrs[k]);
    if (text != null) e.textContent = text;
    return e;
  }
  for (let m = midiLo; m <= midiHi; m++) {
    const y = midiToY(m);
    const isC = (m % 12) === 0;
    svg.appendChild(el('line', { x1: LEFT_PAD, x2: totalW, y1: y, y2: y,
      class: isC ? 'semitone-c' : 'semitone-line' }));
    if (isC) {
      const label = `${'C'}${(m / 12) - 1}`;
      svg.appendChild(el('text', { x: LEFT_PAD - 4, y: y + 3,
        class: 'row-c', 'text-anchor': 'end' }, label));
    }
  }

  // ----- bar / beat lines -----
  D.beats.forEach(t => svg.appendChild(el('line',
    { x1: timeToX(t), x2: timeToX(t), y1: TOP_PAD, y2: TOP_PAD + innerH,
      class: 'beat-line' })));
  D.bars.forEach(b => {
    svg.appendChild(el('line',
      { x1: timeToX(b.start), x2: timeToX(b.start), y1: 0, y2: TOP_PAD + innerH,
        class: 'bar-line' }));
    svg.appendChild(el('text',
      { x: timeToX(b.start) + 3, y: 12, class: 'bar-label' }, `bar ${b.index}`));
  });
  // chord labels along the top
  D.chords.forEach(c => {
    if (!c) return;
    svg.appendChild(el('text',
      { x: timeToX(c.start) + 3, y: 22, class: 'chord-label' }, c.label));
  });

  // ----- onsets -----
  D.onsets.forEach(t => svg.appendChild(el('line',
    { x1: timeToX(t), x2: timeToX(t), y1: TOP_PAD, y2: TOP_PAD + innerH,
      class: 'onset' })));

  // ----- detected note segments -----
  D.notes.forEach(n => {
    const x = timeToX(n.start);
    const w = Math.max(2, (n.end - n.start) * PX_PER_SEC);
    const y = midiToY(n.midi) - PX_PER_SEMI / 2;
    svg.appendChild(el('rect',
      { x: x, y: y, width: w, height: PX_PER_SEMI, class: 'note-rect' }));
    if (w > 32 && n.lsdj) {
      svg.appendChild(el('text',
        { x: x + 3, y: y + PX_PER_SEMI - 2, class: 'note-label' }, n.lsdj.trim()));
    }
  });

  // ----- pitch trace dots -----
  D.pitch.forEach(p => {
    svg.appendChild(el('circle',
      { cx: timeToX(p.t), cy: midiToY(p.midi), r: 1.2, class: 'pitch-dot' }));
  });

  // ----- loop region -----
  let loopA = null, loopB = null;
  const loopRect = el('rect', { class: 'loop-region', x: 0, y: 0, width: 0, height: totalH });
  svg.appendChild(loopRect);
  function refreshLoop() {
    if (loopA != null && loopB != null && loopB > loopA) {
      const x = timeToX(loopA);
      loopRect.setAttribute('x', x);
      loopRect.setAttribute('width', (loopB - loopA) * PX_PER_SEC);
    } else {
      loopRect.setAttribute('width', 0);
    }
  }

  // ----- cursor -----
  const cursor = el('line', { class: 'cursor', x1: timeToX(0), x2: timeToX(0),
    y1: 0, y2: totalH });
  svg.appendChild(cursor);

  // ----- click to seek -----
  svg.addEventListener('click', (ev) => {
    const rect = svg.getBoundingClientRect();
    const x = ev.clientX - rect.left + scroller.scrollLeft;
    audio.currentTime = xToTime(x);
  });

  // ----- loop buttons -----
  document.getElementById('loop_a').onclick = () => { loopA = audio.currentTime; refreshLoop(); };
  document.getElementById('loop_b').onclick = () => { loopB = audio.currentTime; refreshLoop(); };
  document.getElementById('loop_clear').onclick = () => { loopA = loopB = null; refreshLoop(); };

  // ----- speed -----
  const speedEl = document.getElementById('speed');
  const speedVal = document.getElementById('speedval');
  speedEl.addEventListener('input', () => {
    audio.playbackRate = parseFloat(speedEl.value);
    speedVal.textContent = audio.playbackRate.toFixed(2) + 'x';
  });

  // ----- live info update -----
  function updateInfo() {
    const t = audio.currentTime;
    cursor.setAttribute('x1', timeToX(t));
    cursor.setAttribute('x2', timeToX(t));
    document.getElementById('i_pos').textContent = t.toFixed(2);

    // bar / cell
    const bar = D.bars.find(b => t >= b.start && t < b.end);
    if (bar) {
      const cellsPerBar = 16;
      const cell = Math.floor((t - bar.start) / (bar.end - bar.start) * cellsPerBar);
      document.getElementById('i_bar').textContent = bar.index;
      document.getElementById('i_cell').textContent = cell.toString(16).toUpperCase().padStart(2, '0');
    }

    // current detected pitch (closest sample within ±50ms)
    let near = null;
    for (let i = 0; i < D.pitch.length; i++) {
      if (Math.abs(D.pitch[i].t - t) < 0.05) { near = D.pitch[i]; break; }
    }
    if (near) {
      document.getElementById('i_pitch').textContent =
        `${near.f0.toFixed(0)}Hz (MIDI ${near.midi})`;
      document.getElementById('i_lsdj').textContent = near.lsdj || '—';
    } else {
      document.getElementById('i_pitch').textContent = '—';
      document.getElementById('i_lsdj').textContent = '—';
    }

    const chord = D.chords.find(c => c && t >= c.start && t < c.end);
    document.getElementById('i_chord').textContent = chord ? chord.label : '—';

    // loop wrap
    if (loopA != null && loopB != null && loopB > loopA && t >= loopB) {
      audio.currentTime = loopA;
    }

    // auto-scroll cursor into view
    const cursorX = timeToX(t);
    const viewLeft = scroller.scrollLeft;
    const viewRight = viewLeft + scroller.clientWidth;
    if (cursorX < viewLeft + 100 || cursorX > viewRight - 100) {
      scroller.scrollLeft = cursorX - scroller.clientWidth / 2;
    }
  }
  function tick() { updateInfo(); requestAnimationFrame(tick); }
  tick();
})();
</script>
</body>
</html>
"""


PC_NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def chord_notes(label: str) -> list[str]:
    """Return the three triad note names for a chord label like 'C', 'F#m', 'A#'."""
    if not label:
        return []
    is_minor = label.endswith("m")
    root_name = label[:-1] if is_minor else label
    if root_name not in PC_NAMES:
        return []
    root = PC_NAMES.index(root_name)
    third = (root + (3 if is_minor else 4)) % 12
    fifth = (root + 7) % 12
    return [PC_NAMES[root], PC_NAMES[third], PC_NAMES[fifth]]


def lsdj_for_pc(pc_name: str, octave_label: str) -> str:
    """e.g. ('C#', '4') -> 'C#4'."""
    return f"{pc_name:<2}{octave_label}"


def write_chords_txt(chord_per_bar, path):
    with open(path, "w", encoding="utf-8") as f:
        f.write("=== Chord progression (estimated, per bar) ===\n\n")
        # Per-bar runs
        prev, run_start, run_count = None, None, 0
        runs = []
        for c in chord_per_bar:
            if c is None: continue
            if c["label"] != prev:
                if prev is not None:
                    runs.append((run_start, run_start + run_count - 1, prev))
                prev, run_start, run_count = c["label"], c["bar"], 1
            else:
                run_count += 1
        if prev is not None:
            runs.append((run_start, run_start + run_count - 1, prev))
        for s, e, lbl in runs:
            f.write(f"  bar {s:3d}..{e:3d}  {lbl}\n")

        # Lessons per unique chord
        unique = sorted({lbl for _, _, lbl in runs})
        f.write("\n=== Chord lesson (build each chord) ===\n\n")
        f.write("A *triad* is just 3 notes played together: root + 3rd + 5th.\n")
        f.write("  - MAJOR sounds 'happy/bright'  : root + 4 semitones up + 7 semitones up\n")
        f.write("  - MINOR sounds 'sad/dark'      : root + 3 semitones up + 7 semitones up\n")
        f.write("\nFor LSDJ PU2 (harmony), arpeggiate (cycle root→3rd→5th).\n")
        f.write("Common pop arpeggio: cell 00=root, 04=3rd, 08=5th, 0C=3rd (then repeat).\n\n")
        for lbl in unique:
            notes = chord_notes(lbl)
            if not notes: continue
            kind = "minor" if lbl.endswith("m") else "major"
            f.write(f"  {lbl}  ({kind})  =  {notes[0]} - {notes[1]} - {notes[2]}\n")
            f.write(f"    LSDJ arpeggio (PU2 octave 5):  cell 00={notes[0]:>2}5  "
                    f"04={notes[1]:>2}5  08={notes[2]:>2}5  0C={notes[1]:>2}5\n\n")


def write_html(analysis, audio_filename, path, title):
    html = (HTML_TEMPLATE
            .replace("__TITLE__", title)
            .replace("__AUDIO_SRC__", audio_filename)
            .replace("__ANALYSIS_JSON__", json.dumps(analysis)))
    path.write_text(html, encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("outdir")
    ap.add_argument("--type", choices=["vocals", "bass", "drums", "harmony", "auto"], default="auto")
    ap.add_argument("--bpm", type=float, default=None)
    ap.add_argument("--quantize", type=int, default=16)
    args = ap.parse_args()

    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    audio_dst = out / Path(args.input).name
    shutil.copy(args.input, audio_dst)

    print(f"loading {args.input}...", file=sys.stderr)
    y, sr = librosa.load(args.input, sr=22050, mono=True)
    duration = float(len(y) / sr)

    print(f"  {duration:.1f}s @ {sr}Hz", file=sys.stderr)

    if args.bpm:
        tempo = float(args.bpm)
        beat_times = np.arange(0, duration, 60.0 / tempo)
    else:
        tempo, beat_times = librosa.beat.beat_track(y=y, sr=sr, units="time")
        tempo = float(np.asarray(tempo).reshape(-1)[0])  # librosa returns array on newer versions
    print(f"  tempo: {tempo:.1f} BPM, beats: {len(beat_times)}", file=sys.stderr)

    bar_times = list(beat_times[::4])
    if not bar_times or bar_times[-1] < duration:
        bar_times.append(float(duration))
    bar_times = [float(t) for t in bar_times]

    print("  detecting onsets...", file=sys.stderr)
    onset_times = librosa.onset.onset_detect(y=y, sr=sr, units="time")

    pitch_data = []
    drum_hits = []
    if args.type in ("vocals", "bass"):
        fmin, fmax = (80.0, 1100.0) if args.type == "vocals" else (50.0, 350.0)
        print(f"  pyin pitch ({fmin}-{fmax}Hz)...", file=sys.stderr)
        pitch_data = estimate_pitch_pyin(y, sr, fmin, fmax)
        print(f"    {len(pitch_data)} voiced frames", file=sys.stderr)
    elif args.type == "drums":
        print("  classifying drum hits at onsets (kick/snare/hihat)...", file=sys.stderr)
        for t in onset_times:
            drum_hits.append({"t": float(t), "midi": classify_drum_hit(y, sr, float(t))})
    notes = segment_notes(pitch_data) if pitch_data else []
    if drum_hits:
        # Treat each drum hit as a 60ms "note" so it shows up in the timeline.
        for d in drum_hits:
            notes.append({"start": d["t"], "end": d["t"] + 0.06,
                          "midi": d["midi"], "lsdj": DRUM_LABELS.get(d["midi"], "?"),
                          "is_drum": True})
        notes.sort(key=lambda n: n["start"])

    print("  estimating chords...", file=sys.stderr)
    templates = build_chord_templates()
    chord_per_bar = estimate_chord_per_bar(y, sr, bar_times, templates)

    analysis = {
        "filename": Path(args.input).name,
        "type": args.type,
        "duration": duration,
        "tempo": tempo,
        "beats": [float(t) for t in beat_times],
        "bars": [{"index": i, "start": bar_times[i], "end": bar_times[i + 1]}
                 for i in range(len(bar_times) - 1)],
        "onsets": [float(t) for t in onset_times],
        "pitch": pitch_data,
        "notes": notes,
        "chords": chord_per_bar,
    }

    (out / "analysis.json").write_text(json.dumps(analysis), encoding="utf-8")

    # notes.txt — beat-strength legend + per-note lines
    with open(out / "notes.txt", "w", encoding="utf-8") as f:
        f.write(f"=== {Path(args.input).name} ({args.type}) ===\n")
        f.write(f"tempo: {tempo:.1f} BPM, duration: {duration:.1f}s, bars: {len(analysis['bars'])}\n\n")
        f.write("Cell positions in 1 bar (4/4 @ 16th notes):\n")
        f.write("  cell 00 = beat 1   (STRONG, downbeat)\n")
        f.write("  cell 04 = beat 2   (medium, often snare/backbeat)\n")
        f.write("  cell 08 = beat 3   (STRONG)\n")
        f.write("  cell 0C = beat 4   (medium)\n")
        f.write("  cells 02/06/0A/0E = '&' offbeats (8th syncopation)\n")
        f.write("  cells 01/03/05/07/09/0B/0D/0F = 16th-note 'e' / 'a' (faster syncopation)\n\n")
        f.write(f"{'time':>7}  {'bar':>3} {'cell':>4} {'beat':>5}  {'pitch':<5}  duration\n")
        f.write("-" * 60 + "\n")
        for n in notes:
            bar_idx = next((b["index"] for b in analysis["bars"]
                            if b["start"] <= n["start"] < b["end"]), -1)
            cell_in_bar = "?"
            beat_label = ""
            if bar_idx >= 0:
                b = analysis["bars"][bar_idx]
                cell = int((n["start"] - b["start"]) / (b["end"] - b["start"]) * 16)
                cell_in_bar = f"{cell:02X}"
                if cell in (0, 8):       beat_label = "*STRONG*"
                elif cell in (4, 12):    beat_label = "back"
                elif cell in (2, 6, 10, 14): beat_label = "&"
                else:                    beat_label = ""
            dur_ms = (n["end"] - n["start"]) * 1000
            f.write(f"  {n['start']:6.2f}  {bar_idx:>3} {cell_in_bar:>4} {beat_label:<8}  "
                    f"{n['lsdj'] or '???':<5}  {dur_ms:.0f}ms\n")

    # chords.txt — runs + lesson per unique chord
    write_chords_txt(chord_per_bar, out / "chords.txt")

    render_pitch_png(analysis, out / "pitch_trace.png")
    write_html(analysis, audio_dst.name, out / "assist.html", Path(args.input).stem)

    print(f"\nwrote assist pack to {out}/", file=sys.stderr)
    print(f"  open {out / 'assist.html'} in a browser", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
