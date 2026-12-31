# P1 の仕上げの指示書: 見直し、残りの確認、報告

> 更新: 2026-12-31 | 計画は [plan.md](plan.md)。コードの最初の形は親が書いた。それを読み直し、残りを確認して report/p1.md を書く

## 1. 今の状態

`rake edge:html APP=<プログラムかフォルダ> [OUT=] [DESKTOP=1]` で HTML ができる。変更はすべて未コミット (`git diff` と
`edge/html/`・`doc/html_export/`)。`edge/build/` はビルド済み。emsdk の環境設定 (`source ~/emsdk/emsdk_env.sh`) が要る。

親がヘッドレスの Chromium (Linux、`file://`) で確認したこと:

- Ruby の Window のアプリ (Flappy)、全画面 (Shooter)、フォルダ (試験のアプリ、Breakout.py)、BASIC が自動で始まる。
  最初の画面までは、ページのプログラムが動き始めてから 0.2 秒ほど (Lua と BASIC の各 1 回)。
- `/home` のファイルが開き直しても残る (1 → 2 → 3)。別のアプリの HTML からは見えない。
- `boot_mode = "app"`: 終了とエラーでボタンが出て、始め直せる。`boot_mode = "desktop"`: 終わるとデスクトップが残る。
- 440 Hz の音が 440.3 Hz で出て、約 11 秒の間に途切れが無い。音量は本体の初期設定 (7) のままで、ピークは 0.014。
- HTTP で UTF-8 として配っても動く。元の PNG も起動する。

途中で分かったこと (報告に入れる):

- アプリの一覧のロック (`fmrb_app_get_context_by_id`) は、起動の途中ではまだ無い。pump の間 (OS のタスクの外) から取ろうとすると
  永久に待つ。ロックを取らない `fmrb_app_any_user_app` を使った。
- `file://` の Chromium は、AudioWorklet を `blob:` から読めない。`data:` なら読める。
- 起動から 3 秒までに `/home` に書いたファイルが保存されなかった。昨日公開した PNG にもある不具合。直した。
- 起動するとページの題名が消えていた。直した。
- `boot_mode = "app"` では Window のアプリも全画面に広げられる。描き直さないアプリは、Lua Tour で画面が消え、Python Tour と Breakout.py で
  元の大きさのまま左上に出る。Ruby で試した 3 本は広がった。

**作業中の仕様の変更** (2026-12-31 ユーザ)。Window のアプリを全画面に広げない。デスクトップに戻らない設定は、全画面のアプリだけに付ける。

- Window のアプリ (設定なしも含む): いつも `boot_mode = "desktop"` と `startup_app`。終わるとデスクトップを使える。ページのボタンは出さない。
  `DESKTOP=1` を付けても同じ。
- 全画面のアプリ: 既定は `boot_mode = "app"`。`DESKTOP=1` のときは `boot_mode = "desktop"`。
- 判定は `export.mjs` に置き、`.app.toml` と `#---fmrb` のコメントの読み方を端末の実装に合わせる。
- 起動の演出は、設定 (`boot_splash`) で省けるなら省く。

## 2. やること

1. **差分を読む。** 誤り、要らない物、コメントの誤りを直す。特に次を見る。
   - `edge/worker/src/sound.mjs`・`sound_worklet.mjs` (Cloudflare 側と共用。既定の動きを変えていないか)
   - `edge/html/export.mjs` の、題名・パス・ファイルの中身が HTML やスクリプトとして解釈されないか
   - 保存したファイルと、アプリに入っているファイルのどちらを使うかの決まり (`made`)
   - 音: 先頭の操作の前、隠れたタブから戻ったとき、処理が遅れたとき
2. **試験を残す。** `edge/html/` に、`export.mjs` だけの速い試験 (Node.js、ブラウザなし) を置き、`rake edge:html_test` で流せるようにする。
   題名に `<`・`"`・日本語、`-->` を含むファイル、バイナリのファイル、範囲外のパス。
3. **`rake edge:worker:test` の結果を見る。** 親が 1 回流している (場所は起動時の連絡)。落ちていれば原因を調べる。
   音の共用部分をさらに変えたときだけ、`ONLY=sound` で流し直す。
4. **Windows の Firefox・Edge・Chrome (ヘッドレス) で開く。** `file://` で、自動で始まること、キーが効くこと、キーを打った後に
   `fmrbSpeaker` ができて `line` にエラーが出ないこと、開き直して `/home` が残ること。必ず音を消して行う。
   Chromium では、Lua Tour・Python Tour・Breakout.py・Flappy が元の大きさの Window で出て、終わるとデスクトップを使えること、
   Shooter が既定で全画面になり、終了とエラーで始め直せること、Shooter に `DESKTOP=1` で、終わるとデスクトップが出ることも見る。
5. **report/p1.md を書く。** 結果は 1 つの表に、悪い物も同じ表に入れる。plan.md の未確定事項を更新し、`rake docs:index`、
   `ruby ../tools/wording_check.rb .` を 0 件にする。

## 3. 範囲と決まり

- 触ってよいのは `edge/`・`rakelib/edge.rake`・`doc/html_export/`・`doc/README.md` (索引)・`doc/cloudflare/report/png.md` (音と保存の説明)。
  `main/`・`hosted/`・`wasm/`・submodule は触らない。
- **コミット・push・公開・リリースをしない。** スタジオの画面 (P2) は作らない。Cloudflare のアカウントを使うコマンドを流さない。
- コードのコメントは英語で ASCII、文書は常体で事実を淡々と書く。
- 音を鳴らさない (ヘッドレスとミュート)。自分が起動したブラウザ・サーバだけを止め、作った一時ファイルは終わったら消す。
- 重い回帰は流さない (共通のソースを変えていないため)。

## 4. 止まる条件

利用者から見た動きを選ぶ必要が出たとき、範囲の外の変更が要るとき、上の「確認したこと」と食い違う事実が出たとき。
状況を report に書いて返す。
