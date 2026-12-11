# L5s の報告: ストアの「開発中」の印と、複数の参照先

> 状態: 済 | 更新: 2026-12-11 | 印は `.app.toml` の `stage = "dev"`。設定「開発中のアプリも出す」は Config の System、参照先の編集はストアの「Lists」の面。同じ app_id は公式の行を先に、他方は出し元を添えて別の行

## 1. 結論

- **印**: `.app.toml` に `stage = "dev"` (無ければ一般)。family-mruby-apps (worktree apps-l1、feature/bundled-apps) の
  tools/registry.rb が registry.json の `stage` と registry.tsv の A 行の末尾 (min_os の後) に載せる。値が無ければ列ごと
  付けないので、今の 32 本の registry は 1 バイトも変わらない。validate は `"dev"` 以外を断る (selftest に両向きの 2 件)。
  README に節を足した。
- **古いファーム**: ストアは A 行を位置で読み、知らない末尾の列は捨てる (A_FIELDS の数だけ読む)。なので開発中のアプリも
  一般のアプリとして見え、入れられる (ユーザ決定どおり。一覧のファイルは分けない)。版の行 (`1`) は変えていない。
- **ストア (appstore.app.rb)**:
  - Find は既定で stage=dev を出さない。下の設定が on なら出し、行に ` [dev]` を付ける。注記の行に「N in dev hidden」。
  - Installed は入れたアプリを設定に関わらず出す (開発中でも)。
  - 参照先は「main」(公式。`/home/appstore_base.txt` があればその URL が公式の代わり、今の意味のまま) と、利用者が足した
    一覧 `/home/appstore_sources.txt` (1 行 1 URL)。順に読み、公式の行を先に、足した一覧の行を後に並べる。
  - **同じ app_id**: 両方の行を出し、公式の行が先。公式以外の行には `@<名前>` (host。GitHub の raw なら持ち主) を付け、
    詳しい行に `from <名前>`。依存 (requires) は同じ一覧の物を先に、無ければ公式の物を使う。
  - 入れたとき、公式以外から来たアプリは入れた `.app.toml` の末尾に `store_source = "<URL>"` を書く (large_memory と同じく
    digest を取った後に書き足す)。無ければ公式。印は `=` 同じ版 / `^` その一覧に新しい版 / `*` 別の一覧から入れた物。
    更新の確認は記録した一覧の行で行う。別の一覧の行で Install すればそちらに入れ替わる (記録も替わる)。
  - 改ざん検査 (大きさ・全体の sha256・パスの検査) は一覧ごとに同じ。足した一覧が変な id でディレクトリの外を指せないよう、
    id は `[a-z0-9_]` 1〜31 字の行だけ読む (今までの一覧は全部この形)。
  - 一覧の読み込みに失敗した一覧は注記に「<名前>: 理由」を出し、ほかの一覧は出す。全部失敗したときの注記は今までと同じ。
  - (付け足し) 上下キーとホイールで選択を動かし、一覧が窓より長いとスクロールする。今までスクロールの手段が無く、Retro では
    8 本目から選べなかった (ストアが 25 本になると要る。一覧を足すとすぐ要る)。
- **設定の置き場**:
  - 「開発中のアプリも出す」(en: Dev apps in Store) は **Config の System** の 1 行。保存は system_conf でなく
    `/home/appstore_show_dev.txt` ("1"/"0")。理由: ストアの他の設定 (base・sources) と同じく利用者の物で、ブラウザ版では
    /home が IndexedDB で残る (/etc は毎回 bundle から作り直し、残すには main.js の CONF_KEYS と page_settings を
    足す必要がある)。Save で書き、Cancel では書かない (他の行と同じ)。
  - **参照先の編集 (足す・消す・既定へ戻す) はストアの中の「Lists」の面**。Config の行は手描きの左右の切り替えだけで、
    文字入力の部品が無い。足すと Spinel のデスクトップの像が増えるので、FmrbUI の text_field があるストア (mruby の
    アプリ) に置いた。Default は sources と base の 2 ファイルを消して公式だけに戻す。足す・消すとすぐ読み直す。
  - ストアの文言は今までどおり英語だけ (ストアに i18n の仕組みが無い)。Config の行は ja/en。

## 2. 確認

- `rake regress`: 通った (host 45、描画 368)。appstore の 23 件の基準を更新した。差は全部意図どおりで、中身は
  Lists のタブ、縮小画の置き場の名前 (`<id>.png` → `<一覧の番号>_<id>.png`)、find_long の場面の下キーで選択が動く分。
- sim (Retro) で手元の HTTP の口 (CORS つき、`host.docker.internal:8765`) に試験の一覧 (devdemo: stage=dev、
  hello_store v2.0.0: 公式 v1.1.0 と同じ id) を出し、画面で 1 回ずつ:
  - Lists に URL を打って Add → 2 本目として出た。Find は devdemo を出さず「8 apps - retro (1 in dev hidden)」。
  - 同じ id: 公式の Hello Store v1.1.0 が先、試験の物は `@host.docker.internal:8765` 付きの別の行。
  - 試験の hello_store を入れた → digest が通り、`store_source` が記録された。その行が `=`、公式の行が `*`。
    一覧の版を 2.0.1 にして Reload → Installed で `^`、詳しい行が `v2.0.1 (have 2.0.0)`。入れ直して `=`。
  - Config の System の「Dev apps in Store」を ON にして Save → `/home/appstore_show_dev.txt` が "1"。Reload で
    `Dev Demo [dev] @host...` が出た。入れてから設定を "0" にすると Find からは消え、Installed には出た。
  - Lists で main を選んで Remove は断る注記、足した一覧の Remove で消えた。入れた 2 本はストアの Remove で消した。
- Modern (sim、TAB5 の版) とブラウザ版: ストアの Lists の面と Config の System の行が開くところまで (ブラウザ版の
  デスクトップは mruby、Modern は Spinel)。
- `rake regress:screens`: 下の 3 章。
- 大きさ: Spinel のデスクトップの生成物 (linux x86-64) の text +3.3 KB。bss は増えない。data +32 B は sp_sym_names
  (`static const char *const`) の 4 項目で、ESP32 では flash に置かれる (x86 は再配置で .data に入るだけ)。
  内蔵 RAM は増えない見込み (`rake regress:size` は流していない)。パスは定数にせずメソッドの文字列にした (Spinel の定数は
  内蔵 RAM の static なので。最初の版で bss +8 B を見て直した)。
  デスクトップの VM プールは CFG_SETTINGS の 1 行 (小さいハッシュ 1 つ) の分だけ常に増える見込み、`rake regress:run` は
  流していない。

## 3. regress:screens

- 1 回目: retro 9/9・web 5/5・native 7/7・native-keys 5/5 が通り、Modern の 2 組はビルドで落ちた。原因はこちらが同じ
  時に build-linux で `rake build:linux` を流して作業場所がぶつかったこと (コードの問題ではない)。
- `ONLY=modern` で流し直して modern 9/9・modern-480 4/4。合わせて 39 組すべて通った (エディタの 1 打鍵を含む)。

## 4. 残り

- 一覧を足すのは URL の手打ち。Retro の窓では URL の先頭しか見えない (欄は 120 字まで取る)。
- `@<名前>` が長い (host:port) と名前の版が切れる。本物の一覧 (GitHub の raw) なら持ち主の名前で短い。
- 公式の代わりの URL (appstore_base.txt) は画面からは変えられない (Default で消せるだけ)。
- 縮小画の名前が変わったので、/cache/app/appstore に前の `<id>.png` が残る (/cache なので害は無い)。
- 試験の途中、sim の Installed で座標を取り違えて Install を押し、sim の /app/usr (gitignore) の area512_runner を
  0.5.0 から公式の 0.5.1 にしてしまった。戻していない。
- ブラウザ版の公開の studio で開発中を出す URL の指定 (plan の「設定か URL の指定で」) は作っていない (設定で出せる)。
