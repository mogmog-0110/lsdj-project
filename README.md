# lsdj-project

Game Boy のチップチューン用シーケンサ **LSDJ** (Little Sound Dj) で曲を起こすときの作業を、少しでも楽にするためのツール置き場です。

中身は2つに分かれています。

| ディレクトリ | 何をするもの |
|---|---|
| [`lsdj_project/`](lsdj_project/) | 手元の音源ファイル(または audio URL) を demucs で stem 分離し、basic-pitch で MIDI 化したあと、ブラウザ上で**転写の補助ビューア**として並べて見るためのパイプライン |
| [`midi2lsdj/`](midi2lsdj/) | 単線メロディ MIDI を LSDJ の `.sav` に変換する C++ CLI。phrase の重複検出と chain への詰め込みも実装 |

両者は独立に動きます。本来は「reference → stem 分離 → MIDI → 自動で .sav」までを通したかったのですが、自動生成の品質が頭打ちになったため、現状は **MIDI まで自動・LSDJ への打ち込みは人間** という分担で割り切っています。

## ビューア (lsdj_project)

ブラウザで開く転写補助ツール。stem ごとのピッチ/コード/ドラムを並べて見ながら、上のタブで **timeline / phrases** を切り替えられます。phrases モードは LSDJ の phrase grid に合わせて 16 / 32 ステップに量子化したセル表示で、繰り返し検出 (`P00`, `P01`, ...) もしています。

![timeline 表示](docs/img/viewer-timeline.png)

![phrases 表示 (LSDJ phrase grid 形式)](docs/img/viewer-phrases.png)

このスクリーンショットは合成データで生成しています(実際の音源には依存していません)。

## MIDI → sav (midi2lsdj)

`midifile` (Craig Sapp) で MIDI を読み、`liblsdj` (Stijn Frishert) で `.sav` を書きます。両方とも CMake の `FetchContent` で勝手に取ってくるので、CMake と MSVC が入っていれば追加の準備は要りません。

実行イメージ:

```
$ midi2lsdj.exe demo.mid out.sav --map 0:pu1:top
MIDI: demo.mid, TPQ=480, 1 tracks, quantize=4 (1/16 note)
tracks 0 -> PU1 (voice=top, inst=0)
  PU1: 33 cells -> 3 phrase chunks, 1 chain chunks; chains used: 0
tempo: 120 BPM
budget: 3/255 phrases (3 new + 0 exact + 0 K-merge + 0 xpose + 0 fuzzy reused, 1% used)
        1/127 chains  (1 new + 0 reused, 0% used)
        1-row song on the busiest channel
        3 total phrase refs, 1 total chain refs across all voices
        1 K commands emitted (note-off articulation)
wrote out.sav (project 'MIDI2L')
```

複数 MIDI トラックをまとめて 1 ch に乗せる (`--map 7+1:pu2`) とか、量子化を 32 にする (`--quantize 32`) とか、phrase の fuzzy 一致でさらに節約する (`--fuzzy 1`) とかの細かい指定ができます。詳しくは `midi2lsdj/README.md`。

## 必要な環境

- Windows 10 / 11
- Python 3.12 (`lsdj_project/` の方)
- Visual Studio 2022 + CMake + Ninja (`midi2lsdj/` の方)
- GPU は無くても動きますが demucs の stem 分離だけは CPU だと遅いので、できれば NVIDIA GPU

## 同梱しないもの

著作権の関係で、以下はリポジトリには入っていません。

- **LSDJ ROM** … 公式サイト ([littlesounddj.com](https://www.littlesounddj.com/)) で買って自分で配置してください
- **SameBoy** (Game Boy エミュ。動作確認用) … [GitHub](https://github.com/LIJI32/SameBoy) のリリースから取得
- 解析対象の音源・誰かの `.lsdsng` などのサンプル

## ライセンス

このリポジトリにあるコードは MIT で公開しています(`LICENSE` 参照)。`midi2lsdj` がビルド時に取ってくる liblsdj / midifile はそれぞれ独自のライセンスなので、配布物に同梱する場合は確認してください。
