# lsdj_project — 転写補助ビューア

LSDJ で曲を起こすときに、リファレンス音源を眺めながら作業するための補助ツール。

## 何ができるか

1. 手元の音声ファイルを用意する (任意で audio URL から `yt-dlp` で取得)
2. stem 分離する (`demucs` の `htdemucs_6s`)
3. ボーカル/ベースなどの pitched stem を MIDI 化する (`basic-pitch`)
4. それらをまとめてブラウザで眺める (`assist_viewer.html`)

LSDJ への打ち込みは手作業ですが、原曲のキー・コード・タイミング・各楽器の動きが画面上で同期して見えるので、耳コピよりはかなり速くなります。

## セットアップ (Windows + Python 3.12)

```powershell
cd lsdj_project
py -3.12 -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -U pip wheel setuptools

# torch は CUDA に合わせて入れる (RTX 50 系なら cu128)
pip install torch torchaudio --index-url https://download.pytorch.org/whl/cu128

pip install -r requirements.txt

# basic-pitch は依存の TF<2.15 が Py3.12 と合わないので no-deps で
pip install --no-deps basic-pitch
pip install onnxruntime librosa mir_eval scikit-learn scipy resampy soundfile
```

## 使い方

```powershell
$id = 'mysong'

# 1a. 既存の音源ファイルを使う場合: work/<id>/audio/source.wav に置く
New-Item -ItemType Directory -Force -Path "work\$id\audio" | Out-Null
Copy-Item "path\to\your\audio.wav" "work\$id\audio\source.wav"

# 1b. URL から取得する場合 (yt-dlp 経由、任意)
# .\pipeline\01_download.ps1 -Url '<audio-url>' -SongId $id

# 2. demucs で分離 (htdemucs_ft, CUDA)
.\pipeline\02_separate.ps1 -SongId $id

# 3. basic-pitch で各 stem を MIDI 化 (任意。assist_viewer は使わない)
.\pipeline\03_transcribe.ps1 -SongId $id

# 4. 解析と analysis.json 生成
.\.venv\Scripts\python.exe pipeline\lsdj_assist_max.py `
    --mix   work\$id\audio\source.wav `
    --stems work\$id\stems `
    --out   work\$id\assist_max

# 5. ローカル http サーバ起動 (ブラウザが勝手に開く)
.\.venv\Scripts\python.exe pipeline\serve_assist.py
```

`http://127.0.0.1:8765/viewer.html` が開いて、`work/` 以下の解析済みの曲がリスト表示されます。

## ビューアの操作

- 上部の **timeline / phrases** ボタンで表示モード切替
- 左の **STEM TREE** で stem ごとに表示と音の on/off を切替
- 各行のチェックボックス → その stem の音を出すか
- `▶`/`▼` トグル → 子 stem (`other` → harmonic/percussive 等) のドリルダウン
- 各行の `S` ボタン → その branch だけ solo
- 上部 `A` / `B` ボタン → 再生位置で loop 区間を設定
- スペースキーで再生/一時停止、SVG をクリックで seek

## ディレクトリ

```
lsdj_project/
├── pipeline/
│   ├── 01_download.ps1            # URL → wav (yt-dlp ラッパー、任意)
│   ├── 02_separate.ps1            # demucs ラッパー
│   ├── 03_transcribe.ps1          # basic-pitch ラッパー
│   ├── run_demucs.py              # demucs CLI を torchcodec 経由しない版で叩く
│   ├── lsdj_assist.py             # 音響解析の共通関数 (pyin, chord, drum 分類)
│   ├── lsdj_assist_max.py         # 上記を統合した analysis.json 生成スクリプト
│   ├── serve_assist.py            # 簡易 http サーバ + 曲の自動探索
│   └── assist_viewer.html         # ビューア本体 (単一 HTML、外部 JS なし)
├── _kill_port.ps1                 # 8765 使ってるプロセスを止めるユーティリティ
├── requirements.txt
└── work/                          # 曲ごとの作業領域 (gitignore 済)
    └── <song-id>/
        ├── audio/source.wav
        ├── stems/{vocals,bass,drums,guitar,piano,other}.wav
        └── assist_max/analysis.json
```

## 制限

- demucs の `htdemucs_6s` (6-stem) 想定。`htdemucs_ft` (4-stem) でも動くが guitar/piano は other に入る
- basic-pitch は和声 (`other`) で誤検出が多い。最終的に耳で修正する前提
- ブラウザ側は 1 曲につき stem を全部 lazy-load する。stem が多いとメモリを食うので、不要な stem は無くて良い
