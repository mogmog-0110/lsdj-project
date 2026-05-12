"""Run demucs while bypassing torchcodec.

Why: as of torchaudio >= 2.7 / torch 2.11, torchaudio.save() routes through
torchcodec which requires FFmpeg DLLs to be present on Windows. Installing
those is fiddly. We already have `soundfile` (libsndfile, bundled), so
monkey-patch torchaudio.save to use it instead. demucs only saves
floating-point WAV stems — soundfile handles that natively.

Usage (mirrors demucs CLI):
    python pipeline/run_demucs.py -n htdemucs_ft -d cuda:0 -o out_dir input.wav
"""

from __future__ import annotations
import os
import sys

# UTF-8 stdout so emoji / non-ASCII paths don't crash on cp932 consoles.
os.environ.setdefault("PYTHONIOENCODING", "utf-8")
try:
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
except Exception:
    pass

import torch
import torchaudio
import soundfile as sf


def _save_via_soundfile(uri, src, sample_rate=None, channels_first=True,
                        encoding=None, bits_per_sample=None, format=None,
                        compression=None, buffer_size=None, backend=None):
    """Drop-in replacement for torchaudio.save using soundfile."""
    if sample_rate is None:
        sample_rate = 44100
    if isinstance(src, torch.Tensor):
        arr = src.detach().cpu().numpy()
    else:
        arr = src
    # demucs passes channels-first tensors of shape (channels, samples).
    if channels_first and arr.ndim == 2:
        arr = arr.T
    sf.write(str(uri), arr, sample_rate)


torchaudio.save = _save_via_soundfile

# Now invoke demucs's normal CLI entry point.
from demucs.separate import main as demucs_main  # noqa: E402

if __name__ == "__main__":
    demucs_main(sys.argv[1:])
