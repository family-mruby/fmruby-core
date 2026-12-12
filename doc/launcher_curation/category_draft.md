# ランチャーの分類の案 (手直し用の下書き)

自由に書き換えてください。形は崩れても読み取ります。
- 「## タブ」の表: 並び順・英語名・日本語名・タブを残すか (残す/まとめる先/消す)
- 「## アプリ」: 1 行 1 アプリ。`アプリの名前 (置き場所): category` の category を書き換える。
  置き場所の (本体) は今のファームに入っている物、(ストア) はストアだけにある物。
- 決めていない所は「?」のままで構いません。

## タブ

| 順 | category | 英語 | 日本語 | 扱い |
|---|---|---|---|---|
| 1 | (全部) | All | すべて | 残す |
| 2 | development | Develop | 開発 | 残す |
| 3 | tool | Tools | ツール | 残す |
| 4 | game | Games | ゲーム | 残す |
| 5 | media | Media | メディア | 残す |
| 6 | iot | Devices | デバイス | 残す |
| 7 | language | Langs | 言語 | 残す |
| 8 | demo | Demos | デモ | 残す |
| 9 | (入れた物) | Store | ストア | 残す (ストアで入れたアプリ。種類のタブにも出る) |
| x | education | Learn | 学ぶ | demoにまとめる |

## アプリ

### 組み込み (ディレクトリに無い物)
- Shell (本体): development
- Editor (本体): development
- Linux のアプリ (ネイティブ版だけ): tool

### ゲーム
- BlockGame (本体): game
- Board (本体、ストアにもある): game
- Breakout (本体): game
- Flappy (本体): game
- Mahjong (本体、ストアにもある): game
- Othello (本体、ストアにもある): game
- Raycaster (本体、ストアにもある): game
- RPG Demo (本体、ストアにもある): game
- Shooter (本体、ストアにもある): game
- Robo Pilot / Robo Pilot (Python) (本体): education
- Robo Explorer (本体、ストアにもある): education
- Shoot (BASIC) (ストア): game
- AREA512 Launcher (ストア): tool
- AREA512 tour (ストア): demo

### 見る・聴く
- NSF Player (本体): media
- SMF Player (本体、ストアにもある): media
- Image Viewer (本体): media
- Piano (本体、ストアにもある): media
- MIDI APU (本体、ストアにもある): media
- MML (本体): media
- Mic Spectrum (本体、ストアにもある): media
- Video Play (本体、ストアにもある): media
- Music (BASIC) (ストア): media

### 道具・通信
- Welcome (本体): ランチャーにださない
- Weather (本体、ストアにもある): tool
- Chat (本体、ストアにもある): tool
- Talk Board (本体、ストアにもある): tool
- Talk Client (本体、ストアにもある): tool
- Receiving (受け取り) (本体): tool
- Picorabbit (スライド) (本体): tool
- Lottery (ストア): tool
- Paint Pad (ストア): tool

### 作る・調べる
- Sprite Editor (本体): development
- GPIO Viewer (本体): iot
- Serial Terminal (本体): development
- AI Helper (本体、ストアにもある): development

### 言語
- BASIC (本体): language
- Lua (本体): language
- Python (本体): language
- PyBench (本体): language
- C tour (本体): language
- Rust tour (本体): language
- TinyGo tour (本体): language
- Zig tour (本体): language

### 学ぶ
- Kamon (本体、ストアにもある): demo

### デバイス・センサー
- I2C Kbd (本体、ストアにもある): iot
- LED Matrix (本体、ストアにもある): iot
- IMU (本体、ストアにもある): iot
- IMU Graph (本体、ストアにもある): iot
- からだで音 / Body Sound (ストア): iot
- 歩いて進む / Walk Scroller (ストア): iot
- StackChan (ストア、開発中): demo
- StackChan Remote (ストア、開発中): demo

### 見本
- Avatar (本体): demo
- PicoRuby (本体): demo
- Pub Demo (本体): demo
- Sub Demo (本体): demo
- Hello Store (ストア): demo
- Wide Only (ストア): demo

### ランチャーに出さない物
- スタンプのパック stamps_basic (ストア): stamp (ランチャーに出さない?)
- /app/test・/app/debug の試験用 (本体): 今どおり出さない
