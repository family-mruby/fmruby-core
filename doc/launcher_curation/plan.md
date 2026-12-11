# 初めから入れるアプリを絞り、ほかはストアから入れる

> 状態: 進行中 | 更新: 2026-12-11 | L0〜L3 済 (L2b はランチャーの入口を「＋ストア」だけにし、削除で依存を聞く)。実機の像だけの除外 (config/image_exclude_common.txt) と、ストアの 25 本 (family-mruby-apps の feature/bundled-apps、未 push)。公開は次のリリースで

## 目的

配布の像 (storage) に入っているアプリを、初めて触る人に要るものに絞り、ほかは App Store
(family-mruby-apps) から入れる形にする。焼く時間・storage の空き・ランチャーの見通しを良くする。

## 方針 (2026-12-10 ユーザ)

- まず候補の表を作り (L0)、ユーザが選ぶ。動かすのはその後。
- ストアにあるアプリは端末から入れられる (doc/appstore_dirs)。

## 決めたこと (2026-12-10 ユーザ、L0 の表から)

- 像に残す (「迷う」から): wasm のツアー 4 本、Breakout.py、Avatar、Talk Board・Talk、BASIC の見本は Maze (sample_12) だけ。
  ほかの「迷う」(麻雀・AI Helper・Chat・BASIC の Shoot と Music) はストアへ。表で「残す」のものは残す。
- 表で「ストアへ」のものはストアへ (ストアには載せる)。
- Retro と Modern は基本同じものを外す。機種に依るアプリ (Modern だけのものなど) は機種で差が出てよい。
- 外し方: 実機の像だけが読む除外のリスト。ブラウザ版 (Studio) と sim には今までどおり全部入れる。
  **機種ごとに分けられる形**にする (共通のものと機種ごとのもの)。
- debug 9 本・PyBench はストアに載せず、要るときに WiFi で送る (fmrb_rd_fs.rb extra)。
  **GPIO Viewer は実機の像にだけ初めから入れる** (ブラウザ版には要らない)。
- NSF の見本の曲は今のまま (NSF Player は残す)。
- (L1 の後) app_sync の PRUNE=1 は像に無い本体のファイルを今までどおり消す (ストアへ移したアプリの古い写しも、
  WiFi で送った debug も)。image_exclude を PRUNE の対象から外す直しは入れない。
- (L1 の後) RoboExplorer の操縦役の手引き (README.ja.md) はアプリと一緒に配り、端末で読めるようにする。
- (L1 の後) 24 本は本体 (flash/app) を元にし、ストアへはパスを直して写す道具で写す (L1b)。
- (2026-12-10 追加) Kamon と Talk Board・Talk (Asterism の見本、もう一台が要る) も像から外しストアへ。
  ブラウザ版から Serial Terminal も外す (HW の道具)。wasm の hello 4 本はどこからも消す (言語はツアーで足りる、L3)。
  BASIC app demo は作り直す (L4)。
- ランチャー: 分類のタブと、ストアの入口・ストアのアプリの削除を進める (L2)。最近使ったもの・絞り込み・説明の行・印は後で。

## 段

- L0: 候補の表 (instruction_l0.md、report/l0.md)
- L1: 像だけの除外のリスト (機種ごと)、ストアへの登録の準備 (family-mruby-apps の作業ブランチ)、
  名指しの直し (instruction_l1.md、report/l1.md)
- L1b: 本体からストアへ写す道具、RoboExplorer の手引きを端末へ (instruction_l1b.md)
- L2: ランチャーの分類のタブ、ストアの入口と削除 (instruction_l2.md)
- (2026-12-10) StackChan と StackChan Remote は組で、未完成なのでどこにも出さない (像・公開のブラウザ版・ストアのどれにも
  無し。storage_exclude_common に入れた。sim と回帰の道具は使い続ける)。
- L2b (済): ストアの入口は「＋ストア」だけ、ランチャーの削除でも依存を聞く (2026-12-10 ユーザ。タブとキーは L2 のまま。
  判定は FmrbAppDeps でストアと共有。Modern のデスクトップは L2 の後から +6.1 KB、うち 3.9 KB はシンボル表の段。report/l2b.md)
- L5b: P4 共通の区画を app +1 MB・storage −1 MB、デスクトップの TU だけ -Os、Modern の既定を Spinel のデスクトップに
  (2026-12-10 ユーザ。共通の部品の共有はしない。-Os でも mruby より十分速ければよい。inspect の 40 KB は Spinel の PR の候補)
  → 止まった (report/l5b.md): -Os で区画に入る (空き 11〜13%) が、Spinel の大きい回収で読み直しが時々 +330〜440 ms 遅れ
  (sim。mruby は出ない)、DIRAM +80 B。sim では mruby との速さの差が出ない。差分は tmp/l5b/l5b_switch.patch。実機での比べ待ち
- L5g (2026-12-11 ユーザ、W2 の後すぐ): L5f と R1・R2 の後のファームで、P4-Nano の実機で mruby と Spinel のデスクトップを
  比べ直す (読み直し 30 回のプールの増え方と速さ)。内蔵 RAM は Spinel のデスクトップの分として 100 B 以内の増えを許す
  (2026-12-11 ユーザ。L5b の Tab5 +80 B・CoreP4X +88 B は相殺しなくてよい)。通れば、P4 の区画
  (app +1 MB・storage −1 MB、keep_home で焼く)・Spinel の fork (fmrb-ext-gc) の push をユーザに聞いてから既定を切り替える。
- L5g (済、report/l5g.md): P4-Nano で Spinel のデスクトップは読み直し 30 回で使い切り 0、mruby の 0.73 倍の時間、
  内蔵 RAM +80 B。プールが 1 回あたり約 0.75 KB 上がる。keep_home は /app/usr を残さない (P4-Nano のストアのアプリ 14 本が
  消えた。入れ直しはユーザがする)。
- L5h (2026-12-11 ユーザ): 切り替えの前に、sim (Modern、Spinel のデスクトップ) で読み直しを 200 回ほど回し、プールの上がりが
  自動の回収の後に戻るか (ゴミか、溜まるか) を確かめる (instruction_l5h.md)。
- KH1 (2026-12-11 ユーザ): keep_home の控えと書き戻しに /app/usr を足す (ストアから入れたアプリが焼き直しで消えないように)。
  Spinel への切り替えで P4 の区画が変わり、どの P4 の端末も keep_home が一度要るため。
- KH1 (済、report/kh1.md): シリアルの keep_home (MCP の serial も) が /app/usr も控えて書き戻す。像にも同じ名前があれば
  端末の物の app_version が新しいときだけ端末の物。控えは S3 で 16 秒 (/home だけの 2 倍強)。WiFi と read_flash の経路は /home だけ (残件)。
- L5 (済、止まった): Modern のデスクトップを Spinel にする (L2 で Modern の VM プールが +7.2 KB。問題が無ければ Spinel に、2026-12-10 ユーザ)
- L3 (済): wasm の hello 4 本を消す (回帰の道具・SDK の案内の付け替え)。L2 の後
- L4: BASIC app demo の作り直し
- L5s (2026-12-11 ユーザ、L6 の前): **ストアに「開発中」の印を作る**。リポジトリ (family-mruby-apps) にはあるが、
  既定のストアの一覧には出ないアプリを置けるようにする。
  - 目的: 未完成のアプリ (StackChan など) を本体でなくストアの仕組みの中で育てる。開発中でもメインのリポジトリから
    読めるので、実機・ブラウザ版 (公開の studio のストア)・ネイティブ版で、いつもの入れ方のまま動作確認できる。
    AI でアプリを作る環境 (doc/ai_app_dev) でも、作ったアプリを開発中として置き、端末やブラウザで試してから一般に出す
    流れに使う。ストアの CI (形の検査) は開発中のアプリにも通る。
  - 形: アプリの `.app.toml` に `stage = "dev"` のような印を 1 つ足す (2026-12-11 ユーザ: 印は .app.toml)。一覧 (registry.json)
    には載せたまま印だけ付ける。端末のストアは既定で印付きを出さず、設定の「開発中のアプリも出す」で出す
    (ブラウザ版は設定か URL の指定で)。開発中から一般へ出すのは印を消すだけ。
  - 古いファーム (印を知らないストア) では開発中のアプリも見えてよい (2026-12-11 ユーザ)。一覧のファイルは分けない。
  - 参照先: 今は `/home/appstore_base.txt` に URL を 1 行置くとそちらを見る (画面からは変えられない、参照先は 1 つ)。
    改善 (2026-12-11 ユーザ、L5s に含める):
    - Config に「ストアの参照先」を出し、画面から変えられるようにする (既定へ戻す操作も)。`/home/appstore_base.txt`
      はその保存先として使い続ける (今置いている人の設定がそのまま効く)。
    - Config に「開発中のアプリも出す」を並べる。
    - 参照先を複数持てるようにする (公式の一覧と、自分や他の人が公開した一覧を並べて見る)。一覧ごとにどこから来た
      アプリかをストアに表示し、同じ名前のアプリがぶつかったときの扱い (公式を優先するか、両方出すか) は L5s の指示書で決める。
    - ブラウザ版も同じ設定 (Config) で変えられること。
  - 公開のリポジトリなので、隠すのは一覧の見せ方だけで秘密にはならない (人に見せたくない物は入れない)。
- L5s (済、report/l5s.md): `stage = "dev"` を registry の末尾の列に (古いストアには一般に見える)。設定「開発中のアプリも出す」は
  Config の System (保存は /home/appstore_show_dev.txt)、参照先の編集はストアの Lists の面 (Config に文字入力が無いため、
  /home/appstore_sources.txt)。同じ app_id は両方の行、公式が先で他方に出し元。入れた一覧は .app.toml の store_source に。
- L6 (2026-12-11 ユーザ: StackChan・StackChan Remote はストアで開発中の印 (stage = "dev")、body_sound・walk_scroller は一般に出す)
  (2026-12-11 ユーザ、FmrbUI の直し doc/app_writing_feel の後): StackChan 系 (stackchan・stackchan_remote)・
  body_sound・walk_scroller を **fmruby-core の管理から外し、完全にストア (family-mruby-apps) へ移す**。初めから入れない
  (像にも入れない)。特定用途でコアで手入れを続ける必然性が薄いため。
  - 本体側で外すもの: flash/app/demo の 4 本と付属 (walk_scroller/、body_sound.toml、flash/usr/share/sprites/walk_scroller)。
  - 本体側で付け替えるもの (2026-12-11 の grep): 回帰の道具 (tools/regress/scenes/walk_scroller.rb・r6_small_apps.rb・
    sim_run.rb・live.rb・counterparts/steps.rb、test/regress/live/20_streams.rb、rakelib/regress.rake)、
    tools/imu/step_send.rb、rakelib/wasm.rake、test/native/wl/wl_check.rb、imu_graph.app.rb・app/test/step_sensor.app.rb の参照。
    回帰の道具の場面は、ストアの側へ移すか、本体に残る別のアプリへ付け替えるかを L6 の指示書で決める。
  - StackChan は未完成なので、ストアに出すか (公開するか) は移す時に改めて聞く。
- 公開: 次のリリースで、ストアの登録とファームの像を一緒に出す

## 未確定事項

- robo_explorer (1 つのバンドルに 3 本) をストアでどう分けるか (L1 で案を出す)

## 残りの片付け (2026-12-11 ユーザ「ランチャーの企画の残りも」、L6 の後)

- L7a (済、report/l7a.md): BASIC の PLAY の鳴り残りは a667b403 (2026-12-10) で直っていた (新しい PLAY が使わない声に note off、
  終わりと強制終了で消音)。sim の音の測りで確認。ツアーの `:R:R` は同じコミットで外してあり、ツアーはファームと一緒に
  配るので戻さない。
- L7b (済、2026-12-11 ユーザが実機で使えることを確認済み): ランチャーのタブの実機の確認 (L2・L2b の残り)。
- L7c (3.5.2 のリリースのときに回す、2026-12-12): wasm の hello を消した後の SDK とサイトの案内の直し (report/l3.md 4 章の案)。
  公開中の 3.5.1 には hello がまだ入っているので、今直すと 3.5.1 の利用者に誤りになる。リリースのとき、サイトの
  default_apps (hello の段落、ストアへ移した StackChan 系・Walk Scroller ほか、L1 の絞り込み) とまとめて直す。
- リリースの注意に回すもの (直さない): S1 の前と後のファームの間で VM を運べない (report/s1b.md)。

## ストアの一覧の公開 (2026-12-12 ユーザ)

- family-mruby-apps の feature/bundled-apps (35 本、うち 28 本が app_min_os 3.5.2、StackChan の 2 本は stage = "dev") を main へ入れて
  公開するのは、**3.5.2 のリリースと一緒に**する。今 main に入れると、3.5.1 の端末では 28 本が「新しいファームが要る」になる。
  今の公開の一覧 (main) は 7 本なので、ブラウザ版のストアは 1 ページに収まる (不具合ではない)。
