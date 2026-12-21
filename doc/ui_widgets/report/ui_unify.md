# UI の統一の報告: 半径を 1 つに、デスクトップのタブ、自前のボタン

> 指示書: [../instruction_ui_unify.md](../instruction_ui_unify.md) | 計画: [../plan.md](../plan.md) | 前の段: [round_corners.md](round_corners.md)・[tabs.md](tabs.md)

## 1. 半径を 1 つに

- 定数は `FmrbGfx::CORNER_R = 2` の 1 か所 (mrblib/fmrb-gfx-common.rb)。このファイルは mruby の gem にも Spinel の
  プログラム (gen_app_combined.rb) にも入るので、FmrbGfx と FmrbUI のどちらからも読める
- `FmrbGfx#draw_button` の既定の半径を 3 から `CORNER_R` (2) に。FmrbUI の箱 (Button・Toggle・Stepper・タブ) も
  `FmrbGfx::CORNER_R` を引く。`FmrbUI::CORNER_R` は消した (Spinel では定数 1 つが静的な変数 1 つなので、
  写しを置くと増える。消して同じ数のまま)
- 窓の角 `FmrbApp::CORNER_R = 4` は窓の形なので別のまま
- 引数で半径を渡しているアプリは fmruby-core の中に無かった (8 番目の引数を使う所は 0)。既定が変わったので、
  board・othello (卓・直接)・chat・sprite editor・AI helper のボタンが 3 → 2 になった
- 対象外にしたもの (半径に理由が見えるもの): 麻雀のボタン (`u(4)`・1280x720 の `8`。画面の大きさに合わせて
  拡大する値)、tour の見本の図形 (半径 6 を見せる見本)
- FmrbUI を単独で読むホストの道具 (test/fmrb_ui、tools/mahjong_overflow) は、先に fmrb-gfx-common.rb を読むようにした。
  sig (fmrb_gfx.rbs) と doc/reference/screen_helpers.md の「既定 3」も直した

## 2. デスクトップのタブ

1 つのタブの枠 (左右の縦線・角を丸めた上辺・選んだタブの上の帯と下の線の開き) を描く所を
**`FmrbUI.draw_tab_shape(gfx, tx, top, tw, ly, on, bg)`** (fmrb-ui.rb のクラスメソッド、Spinel の strip の外) に切り出し、
FmrbUITabs・設定のダイアログ・ランチャーの 3 か所から使う。ランチャーがスクロールのつまみを
`FmrbUI.draw_scroll_thumb` で部品と共有しているのと同じ形。FmrbUITabs の出す命令は前と同じ (描画の記録の
fmrbui_sheet・appstore に差が出ないことで確認)。字と下の線は呼ぶ側が描く。

| | 設定のダイアログ (cfg_draw_tabs) | ランチャー (draw_launcher_tabs) |
|---|---|---|
| 行の高さ | 14 (部品は 15) | 12 |
| 選んだタブ | 行の上端から。上の帯・下の線が開く・字は THEME_TEXT | 同じ (行の上端はタイトルバーのすぐ下) |
| ほかのタブ | 2 px 下がる、字は THEME_BORDER (薄い) | **1 px** 下がる、字は THEME_BORDER |
| 字の位置 | 選んだタブの字は前と同じ (上端 +3)、ほかはタブと一緒に 2 px 下 | どのタブも前と同じ (+3) |
| 焦点の印 | 選んでいる行が無いときの下線を、印の形 (強調色の 1 px、字の幅、字のすぐ下) に | ランチャーのタブは焦点を持たない (前から印なし) |

- **ランチャーは行が 12 px** で、部品と同じ 2 px の下げと字の下げを入れると、字が下の線に付く (試して写しで
  確認した)。行を高くすると一覧・スクロールバー・窓の高さが動き、NARYA v3 の 318x224 で 3 段目が入らなくなる
  ので、行の高さは変えず、ほかのタブの下げを 1 px にして字は動かさない形にした。字の上下に 1 行ずつ空きが残る
- 設定のダイアログの字は前は地の色を付けて描いていたが、部品と同じく地なし (draw_text_mixed) にした。地は
  直前の draw_panel_frame が塗っているので変わらない
- `cfg_sel_text` (強調色の上の字の色) はタブで使わなくなった (選んだ行だけ)。コメントを直した
- 変えていないもの: タブの位置と幅 (cfg_layout_tabs・lnc_tab_edges)、当たり判定 (handle_config_dialog_click・
  lnc_tab_at)、キー (Tab / 左右 / 上下、PageUp / PageDown / 数字)、ランチャーの < > と並びのスクロール、
  Linux の一覧 (選んだタブ無し)
- sim で確認: 設定のダイアログで右キー → Input、下キーで行を選ぶと印が消える (Retro)。ランチャーでタブの
  クリック、PageDown で並びが送られて Langs まで出る (Retro)、Tools → PageDown で Games (Modern)

## 3. 自前のボタンを寄せる

洗い出しの範囲は main/ruby/default_app・main/ruby/kernel/system_desktop・flash/app (flash/app/usr/area512_* は
外から来たアプリ、flash/app/test は試験なので除いた)。

| 場所 | 前の形 | どうしたか |
|---|---|---|
| default_app/logviewer.app.rb `draw_toolbar` (Lv:・Wrap/Cut) | 四角の塗り + 字 (+4、地付き) | `draw_button` に。字の位置は同じ。当たりは on_event のまま |
| kernel/system_desktop/clock_setting.rb の + / − (6 列 × 2) | 四角の塗り + 字 (+10) | `draw_button` に。字が中央になり 1 px 右へ。当たりは handle_clock_setting_click のまま。選んだ列の色 (CLK_HL) もそのまま |
| flash/app/modern/video_play.app.rb の 5 つ (Play・Pause・Rewind・Open・fps) | 青の塗り + 四角の枠 + 字 | `draw_button` に (枠は無くなる)。当たりは HitAreas のまま |
| flash/app/demo/mml.app.rb の 9 行 | 四角の塗り + 左寄せの字 | 塗りだけ `fill_round_rect` (CORNER_R)。字はキーの文字の列が揃うよう左寄せのまま (draw_button は中央寄せになるため) |
| default_app/appstore/appstore_draw.rb の Pictures | 枠だけ + 字 (地付き) | `draw_button` (地の色) + 丸い枠。字の位置は同じ |
| flash/app/tool/sprite_editor/screen.rb の道具 5 つとダイアログのボタン | `draw_button` の上に四角の枠 (選んでいないとき) | 枠を `draw_round_rect` (CORNER_R) に。前は丸い塗りに四角の枠で角が合っていなかった |
| flash/app/modern/ai_helper/screen.rb `button` | 同上 | 同上 |
| flash/app/modern/chat/screen.rb `bar_button` (タイトル行のボタン) | 四角の枠 + 字 | 枠を丸く |
| flash/app/modern/chat/stamps.rb のスタンプの分類 (タブのように並ぶボタン) | 選んだものは四角の塗り、ほかは四角の枠 | どちらも丸く (形はボタンのまま。動きはこのアプリのもの) |
| flash/app/tool/receiving.app.rb の行の「x」(消す) | 四角の枠 + 字 | 枠を丸く |

- FmrbUI の部品に置き換えたものは無い。どれも毎回描く画面か、当たり・キー・選んだ状態をアプリが持っている
  もので、部品にすると動き (押した見た目・焦点・当たりの持ち方) が変わる。指示書どおり見た目だけ寄せた
- 置き換えなかったもの:
  - 麻雀 (mahjong.app.rb の `button`・mahjong_xl.rb の `xl_button`): もう丸い塗りで、半径は画面の倍率に合わせた値
  - image_viewer の Open・Edit・< >: 箱の無いバーの上の字 (メニューの語の形)。ボタンの絵ではない
  - エディタの終わりの確認の [Y]/[N]/[C]: 字だけで、キーで選ぶ
  - ストアの「to: SD / int.」: ラジオボタンの形
  - デスクトップのダイアログ・メニュー・一覧の行・文字の欄・色見本・ゲームの画面の中の物
  - othello・board・chat の送信とスタンプ・sprite editor・AI helper は、もとから `draw_button`
- **途中で見つけて直した不具合**: video_play の fps のボタンを押しても、次に何かが描かれるまで字が変わらなかった
  (present が無かった)。押したらすぐ出るように 1 行足した (描画の記録で present が 1 つ増える)
- family-mruby-apps のアプリは見ていない (別リポジトリ、指示書の範囲外)

## 4. 大きさ・VM プール

`rake regress:size` (NARYAv3・TAB5): 通過。内蔵 RAM は NARYAv3 が DIRAM・IRAM・other とも +0、TAB5 は DIRAM −432・other +0
(基準は前のリリースの頃のもので、差はこの段より前の変更の分)。Spinel の TU の内蔵 RAM は desktop 96・editor 92 B で基準と同じ
(FmrbGfx::CORNER_R を足し FmrbUI::CORNER_R を消したので、静的な定数の数は変わらない)。

`rake regress:run` (sim、完全な GC の後、バイト): 通過。基準との差:

| 場面 | Retro | Modern |
|---|---:|---:|
| デスクトップ (起動中) | −56 | −48 |
| デスクトップ (閉じた後) | −56 | −104 |
| Kamon | +120 | −104 |
| MML | +152 | +152 |
| FM-Editor | −40 | +40 |
| FlappyDemo | +64 | +64 |
| Transfer | +136 | +104 |

- mruby の VM は FmrbUI のクラスメソッド 1 つ (draw_tab_shape) の分で数十〜150 B。FmrbUITabs は描く所が
  そのメソッド呼び 1 つになり小さくなった。KB に届くものは無い。デスクトップ (Spinel) は基準より少し小さい

## 5. 試験

- `ruby test/fmrb_ui/run.rb`: 全部通過。`ruby test/fmrb_text/run.rb`: draw_button の半径の試験を `FmrbGfx::CORNER_R` に合わせて通過。
  `ruby tools/mahjong_overflow/check.rb`: 255 描画 0 失敗
- `rake regress`: host 48 suites 通過。描画の記録は 2 回変わり、差を数えて形だけと確かめてから別のコミットで基準を更新した
  1. 1 の後: board・othello_direct・othello_table の 81 本。差は `fill_round_rect` の半径の 3 → 2 (758 行) だけ
  2. 3 の後: appstore・logviewer・mml・video_play の 49 本。差は `fill_rect`/`draw_rect` が同じ矩形の
     `fill_round_rect`/`draw_round_rect` (半径 2) に替わった分、字が同じ位置で地なしになった分 (220 行、地の指定を
     除けば同じ)、video_play/playing の present が 1 つ増えた分 (上の不具合の直し) だけ
  - 2 のタブは描画の記録に無い (Spinel のデスクトップ)。FmrbUITabs を draw_tab_shape に替えても appstore・fmrbui_sheet の
    記録に差が無いことで、部品の絵が変わらないことを確かめた
- `rake regress:run`: 通過 (Retro・Modern、6.6 分。上の 4)
- `rake regress:size`: 通過 (NARYAv3・TAB5、8.5 分。上の 4)
- `rake regress:screens`: 38 通過 / 0 失敗 (retro 9/9、modern 8/8、modern-480 4/4、web 5/5、native 7/7、native-keys 5/5。
  13.9 分)。Spinel のデスクトップ・エディタも上がり、エディタの 1 打鍵も通った
- sim (Retro・Modern) で写しを撮りながら、2 と 3 の当たり・キーが前と同じに効くことを確かめた (上の 2、logviewer の
  Wrap ⇔ Cut、video_play の Open と fps、時計の設定の Cancel)

## 6. 写し

手元の作業場所に置いた (公開物には入れない)。Modern は前後、Retro の設定のダイアログは前の段の写しを「前」にした。
ランチャーの Retro は後だけ (All を選んだ所と、PageDown で並びを送って Langs を選んだ所)。拡大は前と後を上下に並べた。

- タブ: 設定のダイアログ (Retro・Modern)、ランチャー (Modern 前後、Retro 後)、設定のダイアログで行を選んで印が消えた所
- ボタン: 時計の設定の + / −、logviewer、video_play、mml、sprite editor (Modern 前後)

## 7. 残り・決めること

- ランチャーのタブは行が 12 px なので、ほかのタブの下げが部品の 2 px でなく 1 px。部品と同じにするなら行を 14〜15 px に
  し、窓の高さ (NARYA v3 の 318x224 で 3 段が入るか) を見直す必要がある
- 麻雀のボタンの半径 (`u(4)`・`8`) は画面の倍率に合わせた値なので残した。寄せるなら `u(FmrbGfx::CORNER_R)` のような形
- chat のスタンプの分類はタブとして働いているが、形はボタンのまま (丸めただけ)。タブの見た目にするなら FmrbUI#tabs に
  置き換える (当たり・選びの持ち方が変わる)
- family-mruby-apps のアプリは見ていない
