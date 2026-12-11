# S9b の報告: sim の Alt・sim の VM プールの記録・ストアの残り 3 つ

> 状態: 済 | 更新: 2026-12-12 | Alt は線の修飾のバイトの空きビットに載せた。VM プールの記録は sim で status_led のタスクを起こしていなかったのが理由。ストアは欄の横送りをストアの側で持ち、Main のボタンで公式の代わりの URL を編集し、縮小画は開いたときに消す

## 1. sim で Alt が届かない

- 修飾のバイトは SDL の keysym.mod の下位バイト (Shift 0x01/0x02、Ctrl 0x40/0x80) のままにし、SDL が下位バイトで使っていない
  0x04 / 0x08 に左右の Alt を畳んだ。名前は fmrb_hid_event.h の `HID_KBD_MOD_*` (線の形のヘッダの 1 か所)。
- 書く側: sdl2-display (graphics-audio の sdl2-display/main.c の send_key) と tools/fmrb_input.rb (`KMOD_ALT = 0x04`)。
  読む側: core の usb_task_linux.c と、ネイティブ版の input_native.c (同じ送り手を読むので揃えた)。
  graphics-audio の中継 (input_handler_ipc.c) はバイト列をそのまま送るので変更なし。
- `docker compose build sdl2-display` 済み。
- sig の `ev_alt?` の「sim では届かない」を消した。skill (fmrb-app-new、git の外) も直した。
- 確認 (sim、Retro): 試しのアプリで key_down ごとに記録 → `key alt+x` で `mod=16 alt=true`、`ctrl+x` で `mod=4 ctrl=true`、
  `x` で `mod=0`。試しのアプリは消した。

## 2. sim で `--- VM Pools ---` が出ない

- 理由: 10 秒ごとの記録は status_led のタスクが出すが、boot.c の Linux 用 init_hardware は `status_led_start()` を
  呼んでいなかった (ESP32 用の init_hardware だけが呼ぶ)。debug_mode は sim でも true。
- 直し: sim (CONFIG_IDF_TARGET_LINUX で FMRB_PLATFORM_HOSTED でないもの) でも起こす。LED は posix の HAL で何もしない。
  ネイティブ版・ブラウザ版 (hosted) は今のまま (範囲の外)。
- 確認: 起動 10 秒後に `--- Task Status ---`・`--- VM Pools ---` (fmrb_kernel と system_desktop の行)・`dump took: tasks=6ms pools=4ms`。

## 3. ストアの残り (appstore.app.rb)

- **URL の欄の横送り**: FmrbUI の text_field に横の送りは無く、長い文字は箱の外 (Add の上と下の行) まで描かれていた。土台は
  変えず、ストアの側で送る: 欄には URL の末尾 (打っている所) だけを置き、左にはみ出した分は `@url_head` に持つ。URL は
  2 つを繋いだ物 (`url_text`)。Backspace で欄が減れば `@url_head` から戻す。全体は 120 字まで。加えて、欄に入りきらない間は
  リストの下の 3 行に URL 全体を折り返して出す。
- **公式の代わりの URL の編集**: Lists の面に「Main」のボタン (Remove・Default の右)。欄が空なら今の main の URL を欄に
  入れ (編集用)、欄に URL があればそれを main にする (appstore_base.txt に書く。公式と同じ URL なら消す。足した一覧に
  同じ物があれば外す)。Default は今までどおり。
- **前の名前の縮小画**: 開いたときに /cache/app/appstore を空にする (`sweep_thumbs`)。@thumbs は毎回空から始まり前の
  ファイルは読まれないので、前の名前 (`<id>.png`) だけでなく全部消してよい。
- 確認 (sim、Retro): 古い名前の `kamon.png` を置いて開く → フォルダが空。長い URL を打つ → 欄に末尾とカーソル、下に全体。
  Main → main の行が替わり (404 の注記)、base のファイルができた。もう一度 Main → 欄に URL。Default → ファイルが消え公式の 7 本。

## 4. 回帰

- `rake regress`: host 45/45、regress 363/363 (描画の記録の変化なし)。

## 5. 残り

- MCP の sim_input・native_input の説明 (tools/mcp/fmrb_mcp_server.rb) に「Alt is dead / not carried」が残る。
  同じ時に別のサブがこのファイルを触っていたので直していない。
- ネイティブ版・ブラウザ版の 10 秒ごとの記録は無いまま。
- ストアの欄の送りはストアだけの物。FmrbUI の text_field 自体が長い文字を箱の外に描くのは土台の課題として残る。
- 終わりの状態: build-linux は既定 (Retro) で作り直した。sim は止めた。
