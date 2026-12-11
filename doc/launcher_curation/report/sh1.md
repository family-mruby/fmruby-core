# SH1 の報告: シェルの Ctrl+C と、大きいファイルの cat を直す

> 状態: 完了 | 更新: 2026-12-11 | Ctrl+C は Ctrl の修飾ビットだけを持つ c (遠隔操作・sim の注入) を見ていなかった。cat はファイルを丸ごと読んで行の配列にしていて、452 KB でプールが尽き、NoMemoryError で shell_task が終わっていた。どちらも shell の Ruby だけで直し、Retro・Modern の sim で止まる・終わる・応えることを確認した

## 1. 結論

- **Ctrl+C**: シェルは Ctrl のキーそのものの key_down (keycode 224/228) を覚えて (`@ctrl_pressed`)、次の c で止める作り
  だった。USB のキーボードと Tab5 の内蔵キーボードは修飾キーの変化を key_down/key_up として送るので、これで止まる
  (sim でも Ctrl を押したまま c を押すと止まった)。止まらないのは **Ctrl のキーの event が来ず、c の event の修飾ビット
  (`ev[:modifier]`) だけに Ctrl が乗る経路**: 遠隔操作 (rd_input.c、tab5_input の `ctrl+c`) と sim の注入の `key ctrl+c`。
  直し: `ev_ctrl?(ev) || @ctrl_pressed` で判定する (すぐ上の貼り付け Ctrl+V と同じ形)。割り当ては変えていない。
- S1b の台本の「Ctrl を押してから c」(`key lctrl` → `key c`) は、Ctrl を押して**離して**から c を押していた。離した
  key_up で `@ctrl_pressed` が消えるので、これは Ctrl+C になっていない (台本の側の問題)。本物の Ctrl+C の取りこぼしは
  上の修飾ビットの経路。
- **cat**: `File#read` で全体を 1 つの文字列にし、`split("\n")` で行の配列を作り、全部を履歴に積んでから最後に
  `trim_history` で切っていた。452 KB の `/help/en.md` で sim のシェルのプールが 1,469,416 / 1,572,864 B まで
  埋まり、取り直しの効かない所で NoMemoryError が出る。`handle_enter` と `cmd_cat` の `rescue => e` は StandardError しか
  受けないので、例外が shell_task の Task を終わらせ (mruby-task は Task の結果に入れるだけで何も出さない)、
  main_loop は回り続けるがキーを読む者がいなくなる。これが「応えなくなる」の正体 (一時のログで `NoMemoryError` を見た)。
  直し: 4 KB ずつ読み、改行ごとに 1 行を履歴に積んでその都度 `trim_history` する。出る行は前と同じ
  (末尾の空行を落とす・空のファイルは `(empty file)`・画面の幅で `...`)。
- 結果 (sim、Retro・Modern とも): Ctrl+C で止まりプロンプトに戻る。452 KB の cat は終わり、その後の `pwd` に応える。
  シェルのプールは cat の間に数 KB〜約 40 KB 増えるだけ (前は約 1 MB 増えて尽きた)。

## 2. Ctrl+C の経路

- キーの受け方: `on_event` (S1 から main_loop の `_spin_wait` が呼ぶ) が key_down を見る。`run` の最中は shell_task が
  `run_foreground` の `@fg_sandbox.wait` で待っていて、main_loop は普通に回っているので、on_event はちゃんと呼ばれる。
  順番の問題 (shell_task と main_loop) ではなかった。
- 判定: 前は `@ctrl_pressed && c`。`@ctrl_pressed` は keycode 224/228 の key_down で立ち、その key_up と、ほかの
  キーの後で消える。
- Ctrl の event の出どころ:

  | 経路 | Ctrl のキーの key_down | c の event の修飾ビット | 前 | 後 |
  |---|---|---|---|---|
  | USB キーボード (usb_task.c、修飾の変化を key_down/up にする) | 来る | 立つ | 止まる | 止まる |
  | Tab5 内蔵キーボード (tab5_keyboard.c、同じ) | 来る | 立つ | 止まる | 止まる |
  | sim の GUI (SDL が LCtrl を 1 つのキーとして送る) | 来る | 立つ | 止まる | 止まる |
  | 遠隔操作 rd_input.c (tab5_input の `ctrl+c`) | 来ない | 立つ | **止まらない** | 止まる |
  | sim の注入 `key ctrl+c` | 来ない | 立つ | **止まらない** | 止まる |

- 修飾ビットだけの Ctrl+C を取りこぼすと、c は `queue_key` で入力に入り、スクリプトが終わった後のコマンド行の頭に
  `c` が付いていた (`crun ...` `ccat ...` が Unknown command になった。直す前の sim で見た)。
- プロンプトで (スクリプトが動いていないときに) 修飾ビットだけの Ctrl+C を押すと、前は c が打たれ、今は何も起きない。
  Ctrl のキーが来る経路では前から何も起きなかったので、経路によらず同じになった。

## 3. cat

- 前の作り (shell_commands.rb `cmd_cat`): 全体を読む (452 KB の文字列 1 つ) → `split("\n")` (約 1 万の文字列と配列) →
  1 行ずつ履歴へ → `handle_enter` の最後で `trim_history`。履歴の上限は `linux_scrollback` (Linux の無い端末は
  見える行の 3 倍、Retro の sim で 57 行。Linux のある端末は 3,000 行) なので、積んだほぼ全部が最後に捨てられていた。
- 今の作り: `File#read(4096)` で読み、前の片の残り (`carry`) とつないで改行を `byteindex` で探し、1 行ごとに
  履歴へ積んで `trim_history`。同時に持つのは 4 KB の片と、履歴の上限ぶんの行だけ。
  - 空の行はすぐ積まず数えておき、空でない行が来たら積む (`split` が末尾の空の行を落とすのに合わせた)。何も出なければ
    `(empty file)`。
  - 改行の無い長い行は、画面の幅 + 1 文字ぶん (1 文字 4 バイトで数える) を超えた先を読むそばから捨てる。どのみち幅で
    切って `...` を付けるので出る行は同じで、改行の無い大きなファイルが 1 つの文字列に戻らない。
  - ファイルは `ensure` で閉じる (前は途中で例外が出ると開いたまま)。
- 出る行が前と同じことは、空・改行だけ・末尾の空行・最後に改行なし・20,000 字の 1 行・UTF-8 と CRLF・無いファイル の
  7 つを sim で cat して、前の作りを CRuby で写したもの (`split("\n")` と幅の切り方) と画面で比べて確かめた。
- `less` (`read_file_wrapped`) もファイルを丸ごと読んで行の配列にする。ページャなので全部の行を持つ作りで、
  指示の範囲 (cat) の外として触っていない (7 章)。

## 4. sim の結果

台本: シェルを開く → 60 文字を一度に打つ → `run /home/s1b/loop.rb` (puts を回し続ける) → Ctrl を押したまま c →
`pwd` → もう一度 run → 修飾ビットだけの `key ctrl+c` → `pwd`。続けて `cat /help/en.md` をプールを 0.3 秒ごとに
読みながら流し、`pwd`。試験のファイルは flash/home/s1b/ (gitignore) に置き、終わったら消した。

| 項目 | Retro (NARYAv3) | Modern (TAB5) |
|---|---|---|
| 60 文字を一度に打つ | 1 つのコマンドになった (前と同じ) | 同じ |
| run の長い出力 | 出続ける (3 秒で約 8 万行。前と同じ) | 同じ |
| Ctrl を押したまま c | 止まり `^C`、プロンプトに戻る (直す前も止まった) | 同じ |
| `key ctrl+c` (修飾ビットだけ) | 止まる (直す前は止まらなかった) | 止まる |
| その後の `pwd` | 応える | 応える |
| `cat /help/en.md` (452 KB) | 終わり、最後の行 (```) まで出る。続く `pwd` に応える | 同じ |
| `cat /help/ja.md` (488 KB) | 約 0.26 秒で終わる | 約 2 秒以内に終わる |

シェルのプール (sim、`ps` の mem_used / 1,572,864 B):

| | cat の前 | cat の間の最大 | cat の後 | シェル |
|---|---|---|---|---|
| 直す前 (Retro) | 454,536 | **1,469,416** | 1,469,416 のまま | 応えない (`pwd` が届かない) |
| 直す前 (Modern、S1b の数) | - | **1,470,584** | - | 応えない |
| 直した後 (Retro) | 667,520 | 671,248 | 616,504 (少し後) | 応える |
| 直した後 (Modern) | 668,368 | 707,480 | 658,464 (ja.md の後) | 応える |

- 直した後の「前」が大きいのは、同じシェルで先に run の長い出力を流した後だから (GC の前のごみ)。cat が足す分は
  数 KB〜約 40 KB で、ファイルの大きさによらない (4 KB の片と、履歴の上限ぶんの行)。ESP32 の 32 ビットでは
  オブジェクトが小さいので、Retro の 800 KB のプールでも余る見込み (実機では測っていない)。
- sim の Retro と Modern でシェルのプールは同じ 1.5 MB (sim の設定)。

## 5. 回帰

- `rake regress`: `host: 45 suites, 45 passed, 0 failed (68.5 s)`、`regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed (1.2 s)`
- `rake regress:screens`: `screens: 39 passed / 0 failed (modern 9/9, modern-480 4/4, retro 9/9, web 5/5, native 7/7, native-keys 5/5; 12.6 min)`。終わった後の build-linux/ は既定 (Retro)

## 6. 変えたもの

- main/ruby/default_app/shell.app.rb: Ctrl+C の判定に `ev_ctrl?(ev)` を足した。「_spin の間は VM ごと待つ」の注釈を
  S1 の後の形 (コールバックは main_loop の `_spin_wait` から呼ばれる) に直した。
- main/ruby/default_app/shell/shell_commands.rb: `cmd_cat` を少しずつ読む形に (`cat_line`・`cat_flush_blank`・`CAT_CHUNK`)。
- 土台 (lib/gems/picoruby-fmrb-app) と C は触っていない。内蔵 RAM は変わらない (Ruby だけ)。

## 7. 残り

- `less` も大きいファイルを丸ごと読む (`read_file_wrapped`)。452 KB を less で開くと同じくプールが尽きる見込み
  (試していない)。直すならファイルの中の位置を覚えて読み直すページャになり、作りが変わる。
- shell_task が StandardError 以外で終わると、シェルは何も言わずに応えなくなる (今回の NoMemoryError がそれ)。
  Task の終わりを見てシェルを閉じる・ログに出すなどは土台の話なので触っていない。
- Linux のある端末 (ネイティブ版) の履歴の上限は 3,000 行。cat の後に 3,000 行を持つので、その端末のプールで足りるかは
  測っていない (ネイティブ版はプールが大きい)。
- 実機 (Retro 800 KB のプール) での cat の確認と、本物のキーボード・遠隔操作での Ctrl+C の確認はしていない。
- S1b の台本 shell_seq.sh の Ctrl+C の行は `key lctrl` (押して離す) なので、使うなら `keydown lctrl ... key c ... keyup lctrl`
  か `key ctrl+c` に直す。
