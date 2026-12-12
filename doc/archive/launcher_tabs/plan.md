# ランチャーのタブを category で決め、左右に送れるようにする

> 状態: 完了 | 更新: 2026-12-12 | T1〜T5 済 (ストアは family-mruby-apps 9036756 で公開、fmruby-core は次のリリースで)。タブを置き場所のディレクトリでなく .app.toml の app_category で決め、本体とストアのアプリを同じタブに並べる。タブの行は ◀▶ で送れる。分類はユーザの手直し (category_draft.md) のとおり

## 目的

3.5.2 のランチャーのタブ (All・Games・Tools・Demos・Languages・Store) は、置き場所のディレクトリで決まる
(launcher.rb の lnc_tab_of)。困ること:

- ストアで入れたアプリは /app/usr にあるので Store のタブにしか出ない。ストアの一覧は category を持っているのに使われず、
  ストアへ移すアプリが増えるほど Games・Tools が痩せる。
- Demos に普段使いのアプリ (Weather・Piano・Kamon・Talk) が混ざる。/app/modern の物は全部 Demos になる。
- タブの数は Retro の 320 px の行に収まる数で決まっていて、増やせない。

## 方針 (2026-12-12 ユーザ決定、doc/archive/launcher_curation/category_draft.md の手直し)

- タブはアプリの `.app.toml` の `app_category` で決める。ストアの一覧の category と同じ名前を使う。
- タブの並び (アプリが 1 本も無いタブは出さない):

| 順 | category | 英語 | 日本語 |
|---|---|---|---|
| 1 | (全部) | All | すべて |
| 2 | development | Develop | 開発 |
| 3 | tool | Tools | ツール |
| 4 | game | Games | ゲーム |
| 5 | media | Media | メディア |
| 6 | iot | Devices | デバイス |
| 7 | language | Langs | 言語 |
| 8 | demo | Demos | デモ |
| 9 | (入れた物) | Store | ストア |

- education は demo にまとめる (タブを作らない。ストアの一覧の education も demo として扱う)。
- ストアで入れたアプリは、種類のタブと Store のタブの両方に出る。
- `app_category` の無いアプリ (利用者が書いた物、古いアプリ) は今のディレクトリの規則で決め、それも無ければ All だけ。
- タブの行に ◀▶ のボタンを足し、行に収まらないタブは左右に送る。端では薄く出す。PageUp/PageDown・数字キー 1〜9 は今どおり
  (タブは 9 本までなので数字で全部に行ける)。
- ランチャーに出さない物: Welcome (launcher_visible = false のまま)、スタンプのパック (stamp。ストアにだけ置く)、/app/test・/app/debug。

## アプリの category (category_draft.md の手直しから)

| category | アプリ |
|---|---|
| development | Shell・Editor・Sprite Editor・Serial Terminal・AI Helper |
| tool | Weather・Chat・Talk Board・Talk Client・Receiving・Picorabbit・Lottery・Paint Pad・AREA512 Launcher・Linux のアプリ (ネイティブ版) |
| game | BlockGame・Board・Breakout・Flappy・Mahjong・Othello・Raycaster・RPG Demo・Shooter・Shoot (BASIC) |
| media | NSF Player・SMF Player・Image Viewer・Piano・MIDI APU・MML・Mic Spectrum・Video Play・Music (BASIC) |
| iot | GPIO Viewer・I2C Kbd・LED Matrix・IMU・IMU Graph・Body Sound・Walk Scroller |
| language | BASIC・Lua・Python・PyBench・C / Rust / TinyGo / Zig のツアー |
| demo | Kamon・Robo Pilot (2 本)・Robo Explorer・AREA512 tour・StackChan・StackChan Remote・Avatar・PicoRuby・Pub Demo・Sub Demo・Hello Store・Wide Only |

## 段

- **T1**: 本体のアプリの .app.toml に app_category を入れる。ランチャーを app_category で分けるように変える (ディレクトリの規則は
  app_category の無い物の後ろ盾に残す)。ストアで入れた物を種類のタブにも出す。タブの名前 (i18n)。
- **T2**: タブの行の ◀▶ と送り。Retro (320 px)・Modern (426・640 px)・480x480 で行に収まらない場合を確かめる。
- **T3**: ストアの一覧の category を表に合わせる (education → demo、AREA512 Launcher → tool、Talk・Weather → tool など)。
  ストアの版を上げ、インストール時に .app.toml の app_category をストアの値で書くか、アプリ側の .app.toml に入れるかを決める。

## 受け入れ条件

- `rake regress` (ランチャーの描画の記録は意図した変化だけ、基準は別コミット)、`regress:screens`。
- sim (Retro と Modern) で、各タブに表の物が並び、ストアで入れたアプリが種類のタブと Store の両方に出る。◀▶ で全部のタブに行ける。
- 内蔵 RAM・デスクトップの VM プールを増やさない (regress:size・regress:run。タブの表はリテラルで、プールに定数の Array を置かない)。

## 結果 (2026-12-12)

- T1〜T3: report/t1.md。T4・T5: report/t4.md。受け入れ条件はすべて満たした: rake regress・regress:spinel・regress:run (デスクトップの
  プールは揺れの範囲)・regress:screens 38/0、sim の Retro・Modern、P4-Nano (640x360、7x4、タブ 8 本が 1 行) でユーザの目視 OK。
- 大きさ: 320x240 は 4x3 (300x202、今まで通り)、426x240 は 5x3、640x360 は 7x4、480x480 は 5x6。
- 自動の読み直しは既存の apps_installed の知らせをストアも送る形。Reload は閉じるボタンの左の、線で描いた丸い矢印。

## 決まったこと

- (決定 2026-12-12) ストアのアプリは自分の .app.toml に app_category を持っている (ストアの一覧はそこから作られる)。入れた物の
  category はその .app.toml から読む。T3 はストアのアプリの .app.toml の値を表に合わせて版を上げるだけ。
- (決定 2026-12-12 ユーザ) ◀▶ は「前・次のタブへ」(PageUp/PageDown と同じ、端では一周)。行は選んだタブが見えるように自動で送る。

## 関連

- doc/archive/launcher_curation/plan.md (L2 のタブ、L5s のストア)、category_draft.md (ユーザの手直しの元)

## T4: ランチャーの大きさを画面に合わせる (2026-12-12 ユーザ「画面に合わせて自動」)

今のランチャーの Window は、どの画面でも LAUNCHER_W 300 x LAUNCHER_H 約 200 の固定で、アイコンは横 4 列
(LAUNCHER_ICON_COLS)。Retro 320x240 ではほぼ全画面だが、640x360・480x480 では小さい。

- 大きさを画面から決める: メニューバー・タスクバーを除いた領域の 8 割ほどを目安に、アイコンの升の大きさの倍数で幅と高さを決め、
  列数と行数をそこから出す。Retro (320x240) は今とほぼ同じになること。
- 画面の大きさが変わったとき (画面のモードの切り替え、ブラウザ版の大きさの指定) に作り直す。
- 固定の定数 (LAUNCHER_W・LAUNCHER_H・LAUNCHER_ICON_COLS と、それから計算している LNC_TABS_W など) をインスタンス変数に
  する。デスクトップの VM プール・内蔵 RAM を増やさない。
- 確かめ: `rake regress` (ランチャーの描画の記録は大きさの変わる Modern の分だけ変わる見込み)、regress:spinel、regress:run、
  sim の Retro・Modern (426x240 と 640x360)・480x480 で 1 枚ずつ。
- T1〜T3 と同じ launcher.rb を触るので、T1〜T3 の後に続けて行う。

## T5: ストアで入れたら自動で読み直す・Reload をアイコンに (2026-12-12 ユーザ)

- **自動の読み直し**: 今はストアが入れた後に launcher_index を消し、「Right-click the launcher to rescan」と出すだけで、
  ランチャーは手で読み直すまで古い一覧のまま。入れた・消した後に、ランチャーが 1 回だけ読み直す (rescan_start の分割の読み直し)。
  知らせ方は実装で決める (案: ストアから desktop への知らせ、または desktop がランチャーを開くときに launcher_index が消えて
  いれば読み直す)。読み直しの最中の操作は今の rescan と同じ扱い。ストアの文言も直す。
- **Reload をアイコンに**: タイトルバーの「Reload (F5)」の文字のボタンをやめ、閉じるボタンの左にアイコンで置く。
  **閉じるボタン (塗った丸) と形で区別が付くこと** (ユーザ): 例えば丸い矢印 (開いた輪と矢じり) を線で描き、塗りの丸にしない。
  F5・右クリックの読み直しは残す。Retro の 320 px でも押せる大きさ。
- T4 の後に続けて行う (同じ launcher.rb とストア)。
