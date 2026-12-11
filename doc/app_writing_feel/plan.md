# アプリの書き味を上げる (描画の後始末・UI 部品・キーの扱い)

> 状態: 進行中 | 更新: 2026-12-11 | W1・W2 済 (見本 3 本・操作キーを scancode に・present_window・KEY_KP_ENTER)。 利用者が書く mruby のアプリで、手で書かされている描画の後始末・当たり判定・キーの読み分けを土台と FmrbUI に寄せ、見本をその形に書き直す。着手の時期は未定

## 目的

アプリの骨格 (FmrbApp を継いで on_create / on_event / on_update を書く、on_update の戻り値で次の呼び出しまでを決める、
publish 1 行で知らせる) は素直で良い。一方で、小さいアプリでも次のことを手で書いている (2026-12-11 の数え)。

対象は利用者が書くアプリ (mruby)。Spinel はシステムの中だけで利用者は触らないので、Spinel の書き方の制約は扱わない。

## 今の姿 (数え: fmruby-core の flash/app 63 本 + family-mruby-apps 28 本、試験のアプリを除く)

### 描画の後始末
- `draw_window_frame` と `@gfx.present` を毎回アプリが書く: 27 本。忘れると枠が消える・画面が変わらない。

### UI 部品
- FmrbUI (lib/gems/picoruby-fmrb-app/mrblib/fmrb-ui.rb、1,479 行) を使っている: 19 本。
- マウスを扱うのに FmrbUI を使わず、当たり判定・中央寄せ (1 文字 6 ドットの前提など) を手で書いている: 15 本。
  stackchan_remote・avatar・led_matrix・ntsc_color_test・robo_explorer・last_words・pub_demo・stackchan・dbg_sample・
  hello_store・paint_pad・area512_runner・weather・encoder8・piano。
  - このうち見本として読まれるもの (pub_demo・hello_store・dbg_sample) から先に書き直す価値が高い。
  - 自前の描画そのものが目的のもの (paint_pad・piano・led_matrix・avatar・area512_runner など) は、ボタンや一覧の
    部分だけ寄せるか、そのままにするかを 1 本ずつ決める。

### キーの扱い
- key_down を扱うアプリ: 34 本。
- `ev[:keycode]` を読む: 9 本 (blockgame・flappy・i2c_kbd・ntsc_color_test・rpg_demo・raycaster・picorabbit・
  smf_player・encoder8)。keycode は環境で値が変わる (Linux の sim では SDL の値が来る。sig/fmrb_app.rbs の注) ので、
  実機と sim で動きが違う元になる。
- `ev[:scancode]` を読む: 23 本。`ev[:character]` を読む: 18 本。`ev[:modifier]` を直接読むものは 0 本 (土台の
  `ev_ctrl?` などを使う形が 1 つだけある)。
- KEY_UP・KEY_ESC などの定数 (sig/fmrb_const.rbs) は多く使われている (KEY_UP 34 か所)。
- 困ること: 「文字が欲しいときは character、場所のキー (矢印・WASD) は scancode、keycode は読まない」という決まりが、
  書き手に伝わる形になっていない。修飾キー (Shift・Ctrl) の判定も、ev_ctrl? 以外は手で書く。かなモード中の扱い
  (text が合成に回る) もアプリから見えにくい。

## 方針 (案)

1. **描画の後始末を土台へ**: on_create・on_event・on_update の後で、描いたものがあれば土台が枠と present を済ませる形
   (書いたアプリはそのまま動く。二重に present しても害が無いことを確かめる)。性能 (present の回数) を増やさない。
2. **UI 部品の入口を整える**: よく手で書かれているもの (ボタン・ラベルの中央寄せ・一覧・文字幅) を FmrbUI の
   短い呼び方で書けるようにする。文字幅は 6 ドット固定でなく、フォントから引く。
3. **見本を書き直す**: pub_demo・hello_store・dbg_sample を FmrbUI と新しい後始末の形で書き直し、fmrb-app-new の
   雛形と sig の doc も合わせる。
4. **キーの扱いを決まりにする**: 
   - 文字は `ev[:character]`、場所のキーは `ev[:scancode]` と KEY_* 定数、keycode は読まない (互換のために残す) を
     sig と雛形に書く。
   - 修飾キーの問い合わせ (`ev_shift?`・`ev_ctrl?`・`ev_alt?`) をそろえる。
   - keycode を読む 9 本を scancode / character に直す (動きが実機と sim でそろう)。
   - 可能なら、読み方の誤り (keycode を英字と比べる等) をエディタの型の支援で注意できるか調べる。
5. **既存のアプリがそのまま動かなくなる土台の変更は、入れる前にユーザに確認する** (2026-12-11 ユーザ)。
   API の削除・名前の変更・引数や戻り値の意味の変更、keycode の値を変える、後始末の自動化で描画の順や present の回数が
   変わる、などが当たる。確認のときは、影響を受けるアプリの本数と名前 (flash/app と family-mruby-apps、ストアのもの) を数えて添える。
   新しい呼び方を足す・古い呼び方を残したまま見本だけ書き換える、のように既存のアプリが動き続ける変更は確認なしで進めてよい。

## スコープ

- 対象: lib/gems/picoruby-fmrb-app (FmrbApp・FmrbUI)、sig/、flash/app の見本と keycode を読むアプリ、family-mruby-apps の
  該当アプリ (別リポジトリ。ユーザの checkout は触らず、作業用の clone か worktree で)、fmrb-app-new の skill。
- 対象外: Spinel の基底 (システムのアプリ用)。Lua・Python・BASIC のアプリの API。

## 受け入れ条件 (案)

- 書き直した見本が、後始末と当たり判定を手で書かずに済んでいる。
- keycode を読むアプリが 0 本。sim と実機で同じキーで同じ動き。
- `rake regress`・`regress:screens`・`regress:run` が通り、VM プールが増えない (増えるなら理由と量を report に)。

## 未確定事項

- 後始末を土台に寄せる形 (自動か、明示の 1 行 `render` にまとめるか)。着手の時期。

## 関連

- doc/app_framework_split/plan.md (土台の C の分割)。doc/codebase_tidy/plan.md (アプリの書き方の整理、完了)。
- sig/fmrb_app.rbs (イベントの型とキーの注)、sig/fmrb_const.rbs (KEY_*)。

## 決めたこと (2026-12-11 ユーザ、W1 の後)

- 描画の後始末: **案 2 と 3** (report/w1.md 3 章)。土台が最初に枠を描き、枠 + present を 1 行の `render` にまとめる。
  古い書き方 (draw_window_frame・present) もそのまま動く。案 1 (present し忘れを土台が済ませる) は入れない。
- テンキーの Enter: `KEY_KP_ENTER` (HID 0x58) の定数を足し、Enter と両方で効かせる (blockgame・smf_player・i2c_kbd)。
- キーの決まり: 英字・数字・矢印・Enter・Esc などの操作は scancode。**配列で場所の変わる記号のキー ([ ] @ など) を刻印で
  選ばせる操作は character**。利用者が打つ文章も character。keycode は読まない。

## W2 の結果 (2026-12-11)

- 最初の枠は土台が前から描いていた (initialize で枠の block を作った時点で描かれる。W1 の「描いていない」は読み違い)。
- 枠 + present の 1 行は `present_window` (`render` は walk_scroller の自前のメソッドに隠され、書き手が自分の描画に付けがちな
  名前なので避けた)。毎周期の枠の描き直しは 11 本から外した (stackchan は大きさを変えられる Window なので残す)。
- `KEY_KP_ENTER` (0x58) を足した。mruby の VM ごとにプールが 48〜104 B 増えるのはユーザが認めた (2026-12-11)。
  Enter と両方効くのは 8 本。公開済みの area512_runner・lottery は版を上げる時に。

## W3 の後 (2026-12-11 ユーザ)

- W3 で HitAreas だけにした piano・ntsc_color_test と、robo_explorer は、FmrbUI の部品 (Button・Toggle) の見た目に合わせる
  (枠線・中央寄せ・押している間の反転・Toggle は離した時に反応)。encoder8 は円のダイヤルなのでそのまま。W4 で。
