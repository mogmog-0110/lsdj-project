# midi2lsdj

MIDI を LSDJ の `.sav` に変換する C++20 のコマンドラインツール。

- `liblsdj` ([stijnfrishert/liblsdj](https://github.com/stijnfrishert/liblsdj)) で `.sav` を書く
- `midifile` ([craigsapp/midifile](https://github.com/craigsapp/midifile)) で MIDI を読む
- どちらも CMake の `FetchContent` で勝手に取ってくる

## ビルド

```powershell
cd midi2lsdj
.\build.ps1                  # Release ビルド (build/bin/midi2lsdj.exe ができる)
.\build.ps1 -BuildType Debug
.\build.ps1 -Clean           # build/ を消してから
```

中身は Visual Studio 2022 の開発環境 (`Launch-VsDevShell.ps1`) を取り込んでから `cmake -G Ninja` を叩いているだけです。

## 使い方

最低限のメロディ転記:

```powershell
.\build\bin\midi2lsdj.exe input.mid output.sav --map 0:pu1:top
```

これで MIDI のトラック 0 の一番上の声部 (chord になっていたら高い方) を LSDJ の PU1 に流し込みます。

複数トラックを 1 ch に重ねる、4ch 全部使う、quantize を変える、phrase の fuzzy 一致で詰めるなど:

```powershell
.\build\bin\midi2lsdj.exe in.mid out.sav `
    --map 10:pu1:top      `
    --map 7+1:pu2:top     `
    --map 6:wav:bottom    `
    --map 11:noi:bottom   `
    --quantize 32         `
    --fuzzy 1
```

### `--map TRACKS:CHANNEL[:VOICE]`

- `TRACKS` … 0始まりの MIDI トラック番号を `+` で連結 (例: `7+1+2`)
- `CHANNEL` … `pu1` / `pu2` / `wav` / `noi`
- `VOICE` … `top` (デフォルト) / `bottom` / `0` / `1` / `-1` (chord の何番目を取るか)

### その他

- `--quantize 16` (16th, デフォルト) / `32` (32nd) / `12` (8分3連) / `24` (16分3連)
- `--fuzzy N` … N セルまで違う phrase を同一視 (ロスあり)
- `--ignore-kills` … K (note-off) の位置だけが違う phrase を同一視 (アーティキュレーション lossy だがメロディは保つ)
- `--tempo N` … MIDI 内の tempo を無視して N BPM を強制
- `--name STR` … `.sav` 内の project 名 (LSDJ の FILE 画面で見えるやつ、デフォルト `MIDI2L`)

## 出力例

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

phrase budget は LSDJ 側の上限 (phrase 255 / chain 127) を超えないことの確認用です。長い曲を詰め込むときは `--fuzzy` や `--ignore-kills` で再利用を増やして節約します。

## dump_sav

同じビルドで `dump_sav.exe` もできます。これで生成した `.sav` の中身が想定どおりか確認できます。

```
$ dump_sav.exe out.sav
file: out.sav
active project slot: 0
inspecting: slot 0, name='MIDI2L'

=== SONG (sequence) ===
    PU1 PU2 WAV NOI
 00  00  --  --  --

=== CHAINS ===
 CHAIN 00: 00 01 02 -- -- -- -- -- -- -- -- -- -- -- -- --

=== PHRASES ===
 PHRASE 00: C 5 I00 ---     D 5 I00 ---     E 5 I00 ---     F 5 I00 ---     ...
 ...

=== INSTRUMENTS ===
 I00 LEAD  pulse  env=0xA0
 I01 HARMO pulse  env=0xA0
 I02 WAV   wave
 I03 NOI   noise  env=0xA1
```

## 現状の制限

- **ドラムの自動マッピング無し**: General MIDI のドラム MIDI でも、ピッチをそのまま LSDJ の NOI に書くだけ。リアルにドラムが鳴ってほしいなら手で instrument 設定が必要
- **複雑な chord は欠落**: 1 つの MIDI トラックを 1 つの LSDJ ch に流す前提なので、3 音以上の chord は `--map` を複数並べて (e.g. `--map 0:pu1:top --map 0:pu2:0`) 別 ch に振り分ける必要あり
- **transpose-aware dedup** は実装済 (同じパターンを別キーで再利用) だが、効果がある曲とそうでもない曲がある

## ディレクトリ

```
midi2lsdj/
├── CMakeLists.txt
├── build.ps1                # 直叩き用ビルダ
├── src/
│   ├── main.cpp             # CLI orchestrator
│   ├── args.{h,cpp}         # 引数パース
│   ├── voice.{h,cpp}        # MIDI -> 量子化された note grid
│   ├── packer.{h,cpp}       # phrase/chain への詰め込みと dedup
│   ├── instruments.{h,cpp}  # LSDJ instrument のデフォルト設定
│   ├── lsdj_compat.h        # liblsdj の関数を C++ から扱う薄いラッパ
│   └── dump_sav_main.cpp    # dump_sav.exe のソース
└── (tests/ … 将来 gtest を入れる予定の場所)
```
