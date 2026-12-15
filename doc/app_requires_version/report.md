# 依存のアプリの版の下限: 報告

> 指示書: doc/app_requires_version/instruction.md | 計画: plan.md | 2026-12-15

## 作ったもの

### family-mruby-apps (feature/requires-min、ecabebe)

- 書き方: `.app.toml` に 1 行のインラインテーブル
  `app_requires_min = { rd_engine = "1.2.0" }`。`app_requires` は名前の配列のまま。
  端末の tomlc99 で読めることはホストでコンパイルして確認。spawner とランチャーのメタデータの読み
  (fmrb_app_meta の value_text) は表の値を飛ばすので壊れない。
- tools/manifest.rb: 1 行の `{ 名前 = "文字列", ... }` を Hash として読む (値は文字列だけ、
  名前の重複は誤り)。`[表]` は今までどおり断る。
- tools/validate.rb (`check_requires_min`): インラインテーブルであること、版が `<n>.<n>.<n>`、
  名前が `app_requires` にあること、一覧の依存の `app_version` が下限以上 (数で比べる)。
- tools/registry.rb: registry.json のアプリの欄に `requires_min` (名前 → 版。書いたときだけ)。
  registry.tsv は I 行の後に `Q <TAB> id <TAB> version` を 1 項目 1 行。
- selftest に 6 例 (満たす例 1・下限が新しすぎ・app_requires に無い名前・版の形・文字列で書いた・
  値が数)。README の Dependencies に書き方と、古い店のために `app_min_os` も書くこと。
- 今は使うアプリが無いので registry.json / registry.tsv は変わらない。

### fmruby-core (develop)

- 6676517e `feat(appstore)`: main/ruby/default_app/appstore.app.rb
  - `parse_tsv` が `Q` 行を直前のアプリの `requires_min` (`{"id","version"}` の配列。
    `files` と同じ形) に入れる。
  - `add_dependencies`: 入っている依存の版が下限より古ければ、入っていないときと同じく計画に入れる
    (一覧の版で入れ替わる)。一覧の依存が下限より古ければ `needs <名前> <下限>+, the list has <版>`
    で止まる。比べるのは既存の `version_cmp` (min_os と同じ)。
  - 詳細の行: `dependency_names` を `dependency_note` にし、`also installs X` に
    `also updates Y to <版>` を足す (両方あれば `, ` でつなぐ)。それ以外の画面・操作は変えていない。
  - doc/app-distribution/spec.md: 3.2 に `app_requires`・`app_requires_min`・`app_min_os`
    (これまで表に無かった) と下限の注、5.2 に `Q` 行。
  - tools/store_tsv_compat.rb (新規): 下の「古い店で確認した方法」の道具。
- 908f958d `test(regress)`: 店の場面 2 つと基準 (下の「確認」)。

## TSV の字

`Q`。使われている字は `1` (版の行)・`A`・`F`・`I` で、重ならない。

## 古い店 (3.5.3) で確認した方法

`ruby tools/store_tsv_compat.rb [--ref 3.5.3] registry.tsv`。`git show 3.5.3:main/ruby/default_app/appstore.app.rb`
の店の全文を空の `FmrbApp` の上に CRuby で読み込み、その版の店自身の `parse_tsv` に一覧を読ませる
(写しではなく、端末で動いているコードそのもの)。例外・nil (一覧を断った)・0 件なら落ちる。

一覧は apps の写しで 1 本に `app_requires_min` を足して `rake registry` で作った (38 本、`Q` 1 行)。

- `--ref 3.5.3`: 38 本を読み、`Q` を足したアプリも `requires` が前と同じに見える。ok
- `--ref 3.4.0`: ok
- `--ref HEAD` (この変更の後): `requires_min=[{"id"=>"paint_pad","version"=>"1.1.0"}]` が読める

3.5.3 の `parse_tsv` は `I` 行も知らない (`A`/`F` だけ) ので、`Q` は今の `I` 行と同じ道で読み飛ばされる。

## 確認

- apps: `rake` (validate・registry・selftest 61 例・runtime_test) が通る。registry は差分なし。
- core: `rake regress` → host 47 suites 通過、描画 367 runs 通過 (親も再現)。既存の店の場面の基準は変わらない。
  新しい場面 2 つ (Retro のみ) の基準を足した:
  - `appstore/install_updates_dep`: deep 1.0.0 が入った所で deep 2.0.0 以上を要るアプリを選ぶと
    詳細が `v1.0.0 also updates Deep to 2.0.0`、Install で deep 2.0.0 → アプリの順に入る
    (`installed with Deep.`)。
  - `appstore/install_dep_too_old`: 下限 3.0.0 (一覧は 2.0.0) で何も入らず
    `needs Deep 3.0.0+, the list has 2.0.0`。
- sim (Retro): 手元の一覧を PC の HTTP で出し、/app/usr に paint_pad 1.0.0 を置いて、weather に
  `app_requires_min = { paint_pad = "1.1.0" }` を足した一覧から weather を入れた。詳細は
  `v1.0.1 also updates Paint Pad to 1.1.0`、取りに行った順は paint_pad の 2 本 → weather の 2 本、
  終わって paint_pad の .app.toml は 1.1.0、note は `installed with Paint Pad.`。
  画面の写しは導入前と導入後の 2 枚 (gmktec の共有の fmrb_screenshots/2026-12-15_app_requires_min/)。
  試しに置いたものは消し、sim は下ろした。

## 見立てと違った事実

- 指示書は「店は Spinel (標準) で動く」としていたが、店 (appstore.app.rb) は Spinel の生成物に無く、
  mruby のバイトコード (main/ruby/default_app/mrb/appstore.c) で動く。書き方の注意 (型の絞れる形、
  Regexp を使わない) はそのまま守った。
- spec.md 3.2 には `app_requires`・`app_min_os` がこれまで載っていなかったので、一緒に足した。

## 残件

- 依存の更新は、その依存を使うほかのアプリにも効く (計画の「未確定」のまま。店は知らせない)。
- 同じ依存に別の下限を言うアプリが依存の木に 2 つあるとき、先に見た方の下限で決まる
  (`seen` で 1 度しか見ない)。今は 1 段の依存しか無いので起きない。
- 下限の要るアプリは `app_min_os` をこの機能の入った版 (次のリリース) にする。
