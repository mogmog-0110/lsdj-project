"""Local HTTP server + unified viewer for the LSDJ assist tool.

Auto-discovers preprocessed songs (any work/<id>/assist_max/analysis.json),
writes work/index.json, copies the static viewer into work/, then serves the
work/ directory and opens the browser at the viewer.

Usage:
    python pipeline/serve_assist.py [--port 8765] [--song <id>]
"""

from __future__ import annotations
import argparse
import http.server
import json
import os
import shutil
import socketserver
import sys
import threading
import time
import webbrowser
from pathlib import Path


PROJECT_ROOT = Path(__file__).resolve().parent.parent
WORK = PROJECT_ROOT / "work"
VIEWER_SRC = Path(__file__).resolve().parent / "assist_viewer.html"


def discover_songs() -> list[dict]:
    """Find work/<id>/assist_max/analysis.json and return a sorted list."""
    songs = []
    for p in sorted(WORK.iterdir() if WORK.exists() else []):
        if not p.is_dir():
            continue
        meta = p / "assist_max" / "analysis.json"
        if not meta.exists():
            continue
        try:
            data = json.loads(meta.read_text(encoding="utf-8"))
            songs.append({
                "id": p.name,
                "title": data.get("title", p.name),
                "tempo": data.get("tempo"),
                "duration": data.get("duration"),
                "bars": len(data.get("bars", [])),
            })
        except Exception as e:
            print(f"  skip {p.name}: {e}", file=sys.stderr)
    return songs


def write_index(songs: list[dict]) -> None:
    (WORK / "index.json").write_text(
        json.dumps({"songs": songs}, indent=2), encoding="utf-8")


def stage_viewer() -> None:
    """Copy the viewer into work/ so all data + viewer share one origin."""
    shutil.copy(VIEWER_SRC, WORK / "viewer.html")


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, fmt, *args):  # silence per-request noise
        pass

    def end_headers(self):
        # Disable caching so analysis.json updates show up immediately.
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--song", type=str, default=None,
                    help="open viewer pre-pointed at this song id")
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()

    if not WORK.exists():
        print(f"work/ not found at {WORK}", file=sys.stderr)
        return 1

    songs = discover_songs()
    if not songs:
        print("no preprocessed songs found in work/<id>/assist_max/", file=sys.stderr)
        print("  run pipeline/lsdj_assist_max.py first", file=sys.stderr)
        return 1
    write_index(songs)
    stage_viewer()

    print(f"discovered {len(songs)} song(s):", file=sys.stderr)
    for s in songs:
        bpm = f"{s['tempo']:.1f}" if s.get("tempo") else "?"
        dur = f"{s['duration']:.0f}s" if s.get("duration") else "?"
        print(f"  - {s['id']:30s} {bpm:>6} BPM  {dur:>5}  {s['bars']} bars",
              file=sys.stderr)

    os.chdir(str(WORK))
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("127.0.0.1", args.port), QuietHandler) as httpd:
        url = f"http://127.0.0.1:{args.port}/viewer.html"
        if args.song:
            url += f"?song={args.song}"
        elif songs:
            url += f"?song={songs[0]['id']}"
        print(f"\nserving at {url}", file=sys.stderr)
        print("Ctrl-C to stop", file=sys.stderr)
        if not args.no_browser:
            threading.Thread(target=lambda: (time.sleep(0.5),
                                             webbrowser.open(url)),
                             daemon=True).start()
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nstopped.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
