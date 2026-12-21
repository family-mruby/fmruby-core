# タブの部品の報告: FmrbUI#tabs と、ストアのタブの置き換え

> 指示書: [../instruction_tabs.md](../instruction_tabs.md) | 計画: [../plan.md](../plan.md) の「タブ」 | 見た目の基準: doc/rack_server/report/n13.md

## 1. 足した部品

```ruby
@ui.tabs(:tabs, 0, 2, w, 15, ["Find", "Installed", "Lists"], selected: 0)
# ...
case @ui.handle(ev)
when :tabs then show_face(@ui.value(:tabs))
end
```

- 形は `tabs(id, x, y, w, h, labels, selected: 0, text_size: nil)`。x から左詰めでタブを並べ、下の線を w いっぱいに引く
- イベント: クリック (離したとき、ほかの部品と同じ) で選ぶ。**選びが変わったときだけ** handle が id を返す
  (Stepper と同じ。選んでいるタブをもう一度押しても返らない)。`@ui.value(:tabs)` が添字
- キー: タブをクリックすると焦点を持ち、左右のキーで隣へ移る (端で止まり巡回しない。Enum と同じ)。`@ui.focus(:tabs)` でも渡せる。
  Esc で焦点が外れるのは文字の欄と同じ。焦点の印は描かない (選んでいるタブが常に見えているため)
- `set_value`/`value`・`move`・`set_visible`・`set_enabled` は既存の口がそのまま効く。`set_label` は足していない (ストアで要らないため)
- 見た目は N13 のまま: 枠線だけで塗らない、選んでいるタブは 2 px 高く上辺に強調色 (THEME_HIGHLIGHT) の帯、下の線が開いて中身と
  つながる、字が濃い (THEME_TEXT)。ほかは字が薄い (THEME_BORDER)
- タブの幅は字の幅 + 12 (最小 24、どちらも文字の倍率をかける)、間は 2 px。字は切らない (短い字を渡す)
- **部品が塗るのはタブの所と下の線だけ**。最後のタブより右 (線の上) はアプリの物で、そこへのクリックもアプリに届く。
  ストアの再読み込みの印と Pictures はこの余地にそのまま置いた

### 使わないアプリに載せない作り

- クラス `FmrbUITabs` (FmrbUI::Widget の子) は `mrblib/fmrb-uitabs.rb` に置き、gem の遅らせて読むまとまり (mrbgem.rake の
  lazy_groups に `uitabs`、src/lazy_mrblib.c の表に `FmrbUITabs`) に入れた。`FmrbUI#tabs` が初めてこの名前を引いたときに読む。
  スプライト・タイルマップと同じ仕組み (doc/followups_2026_12 X2)
- 名前は FmrbUI の中 (`FmrbUI::Tabs`) でなく最上位にした。遅らせて読む仕組みが Object の名前で引くためと、FmrbUI の定数の表を
  増やさないため。大きさは定数にせず数で書き、幅の配列も 1 つにした (使うアプリの VM を小さくするため)
- fmrb-ui.rb に足したのは `tabs` のメソッド 1 つだけ。焦点を持てるかは既存の `Widget#focus(on)` の戻り値で答える形にした
  (基底は false、文字の欄とタブは true)。新しいメソッドを基底に足さないため。キーは scancode を渡す (`type_key(code, scancode)`。
  keycode は機種で違う。文字の欄は文字しか見ないので動きは同じ)
- Spinel のプログラム (デスクトップ・エディタ) には入れない。`tabs` は `#:spinel-strip-begin/end` で外した。ランチャーと設定の
  ダイアログのタブ (Spinel) とエディタのファイルのタブは指示書どおり触っていない

## 2. ストアの変わったところ

- `build_ui` で `@ui.tabs(:tabs, 0, TABS_TOP, area_w, TAB_ROW_H, TAB_LABELS, selected: face_index)`。
  `on_event` の `case` に `when :tabs` を足して面を切り替える。`set_face` は部品の選びも合わせる
- 消したもの: 自前のタブの描画 (draw_tabs の本体) と当たり判定 (tab_row_click のタブの部分)、`TAB_PAD`。
  tab_row_click は再読み込みと Pictures のクリックだけになった。再読み込みの印は draw_screen が直接描く
- **見た目は同じ**: sim の前後の写しを画素で比べ、メニューバー (時計) を除いて差 0 画素 (Retro の Find・Installed・Lists、
  Modern の Find)
- **動きで増えたもの**: タブをクリックした後は左右のキーで面が変わる (前は左右は何もしなかった)。起動直後は焦点を持たせていない
  ので、クリックするまでは前と同じ。起動から焦点を持たせる (`@ui.focus(:tabs)` を 1 行) と最初から左右が効くが、ストアの
  動きが変わる選び方なので入れていない (下の 6)
- 描画の記録 (`rake regress`) の差は、appstore の 32 本で次の 4 種類だけ:
  1. 順序: 再読み込みの印が先、タブは flush で描かれる
  2. 消す矩形: 行全体 `fill_rect 1 11 278 17` → タブの所だけ `fill_rect 1 13 148 14` (その上の 2 行は clear_user_area が消している)
  3. タブの字: `text ... bg=#FF defaultx1` → `textm ... x1` (部品は混在の描き方。ASCII は同じ画素)
  4. `present` が 1 回増える場面がある: 一覧が空で Install などのボタンが出ていない面。前は flush が何も描かず present しなかったが、
     今はタブを描くので flush が present する。ボタンが出ている面では前から flush が途中で present していたので、同じ形になった
     だけ。確認ダイアログの開いた後の flush でタブも描き直す (ダイアログとは重ならない)
- 基準は別のコミットで更新した

## 3. VM プール (sim、完全な GC の後、バイト)

同じ場面を前後で: ストアを起こして公式の一覧を読み終えた所 (起動)、Installed → Lists → Find とクリックして戻った所 (一巡)。
「前」は 7d962a75 (この段の前) の build-linux、「後」は変更後。測りはデバッグサーバの gc の後の ps。

| 場面 | Retro 前 | Retro 後 | 差 | Modern 前 | Modern 後 | 差 |
|---|---:|---:|---:|---:|---:|---:|
| ストア 起動 | 764,544 | 765,216 | +672 | 983,264 | 983,616 | +352 |
| ストア 一巡 | 766,200 | 766,840 (左右キーの後) | +640 | 987,392 | 987,704 | +312 |
| Kamon (タブを使わない FmrbUI のアプリ) | - | - | - | 253,832 | 253,904 | +72 |

- ストアの増えは、遅らせて読むクラス (メソッド 13) と部品 1 つから、消したストアの描画・当たり判定を引いた分。KB に届かない。
  最初の形 (FmrbUI::Tabs + 定数 5 つ + 幅の配列 2 つ) は Retro で +1,408 だったので、上の作りに直した
- Kamon の +72 は `FmrbUI#tabs` のメソッド 1 つ分。クラスは載らない
- `rake regress:run ONLY=retro`: 通過。デスクトップ・Kamon・エディタ・Flappy などの値は基準の幅の中 (Kamon -344、エディタ・Flappy 0)
  で、使わないアプリは増えていない

## 4. 試験

- `ruby test/fmrb_ui/run.rb`: 全部通過。タブの試験を足した (描く矩形と線と字の位置、選んだタブの開き、クリックで選ぶ・同じタブ・
  取り消し・すき間・右の余地は当たらない、選びが変わったときだけ描き直す、左右のキーと端、焦点がボタンや文字の欄と行き来する、
  set_value の端、move の後の当たり、隠した後は当たらない、最小幅)
- `rake regress`: host 48 suites 通過、描画の記録は appstore の差 (上の 2) を見て基準を更新し、全部通過
- `rake regress:run ONLY=retro`: 通過 (上の 3)
- `rake regress:screens`: 下の 5 に結果
- sim (Retro・Modern) でストアを操作: タブのクリックで 3 面を行き来、左右のキーで移る (Retro: Lists から左 2 回で Find、右で
  Installed、下で選びが動く。Modern: 右で Installed、もう一度右で Lists)、再読み込みの印のクリックで一覧を読み直す。
  写しは手元の作業場所に置いた (公開物には入れない)

## 5. regress:screens

38 通過 / 0 失敗 (retro 9/9、modern 8/8、modern-480 4/4、web 5/5、native 7/7、native-keys 5/5。13.6 分)。
Spinel のデスクトップ・エディタ (fmrb-ui.rb の焦点の変更が入る) も上がり、エディタの 1 打鍵も通った。

## 6. 決めること・残り

- ストアの起動から左右のキーを効かせるか (`@ui.focus(:tabs)` の 1 行)。今はタブをクリックした後だけ効く
- 焦点の印は描いていない。文字の欄のように枠の色で見せるなら、N13 の見た目が焦点のある間だけ変わる
- `set_label` (タブの字を変える) は要るアプリが出てから
