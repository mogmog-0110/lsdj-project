# lsdj-project

Game Boy のチップチューン用シーケンサ LSDJ（Little Sound Dj）で曲を起こす作業を補助するツール集です。

リポジトリには、次の 2 つが含まれます。

| ディレクトリ | 内容 |
|---|---|
| [`lsdj_project/`](lsdj_project/) | 手元の音源ファイルまたは audio URL を demucs で stem 分離し、basic-pitch で MIDI 化します。結果をブラウザ上に並べ、転写を補助するパイプラインです。 |
| [`midi2lsdj/`](midi2lsdj/) | 単線メロディ MIDI を LSDJ の `.sav` に変換する C++ CLI です。phrase の重複検出と chain への詰め込みも実装しています。 |

両者は独立して動きます。当初は「reference → stem 分離 → MIDI → 自動で `.sav`」までを通す構成を目指していましたが、自動生成の品質が頭打ちになりました。現在は MIDI までを自動化し、LSDJ への打ち込みは人が行います。

## ビューア（lsdj_project）

ブラウザで開く転写補助ツールです。stem ごとのピッチ、コード、ドラムを並べて確認し、上部のタブで timeline と phrases を切り替えられます。

phrases モードでは、LSDJ の phrase grid に合わせて 16 または 32 ステップに量子化したセルを表示します。繰り返しも検出し、`P00`、`P01` のように示します。

![timeline 表示](docs/img/viewer-timeline.png)

![phrases 表示 (LSDJ phrase grid 形式)](docs/img/viewer-phrases.png)

スクリーンショットには合成データを使用しています。実際の音源には依存していません。

## MIDI から sav への変換（midi2lsdj）

MIDI の読み込みには `midifile`（Craig Sapp）、`.sav` の書き込みには `liblsdj`（Stijn Frishert）を使用します。どちらも CMake の `FetchContent` で取得されるため、CMake と MSVC があれば追加の準備は不要です。

実行例です。

```console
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

複数の MIDI トラックを 1 ch にまとめる場合は `--map 7+1:pu2` を指定できます。`--quantize 32` で量子化を 32 に変更し、`--fuzzy 1` で phrase の fuzzy 一致による節約も行えます。詳細は [`midi2lsdj/README.md`](midi2lsdj/README.md) を参照してください。

## 必要な環境

- Windows 10 / 11
- `lsdj_project/` では Python 3.12
- `midi2lsdj/` では Visual Studio 2022、CMake、Ninja
- GPU がなくても動作します。ただし、demucs の stem 分離は CPU では遅いため、NVIDIA GPU を推奨します。

## リポジトリに含まれないもの

著作権上の理由から、以下は同梱していません。

- LSDJ ROM。公式サイトの [littlesounddj.com](https://www.littlesounddj.com/) で購入し、自分で配置してください。
- SameBoy。動作確認に使用する Game Boy エミュレータです。[GitHub のリリース](https://github.com/LIJI32/SameBoy) から取得してください。
- 解析対象の音源や、第三者の `.lsdsng` などのサンプル。

## ライセンス

このリポジトリのコードは MIT ライセンスで公開しています。詳細は `LICENSE` を参照してください。

`midi2lsdj` がビルド時に取得する `liblsdj` と `midifile` には、それぞれ独自のライセンスがあります。配布物へ同梱する場合は、各ライセンスを確認してください。
