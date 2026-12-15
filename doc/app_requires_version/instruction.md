# 依存のアプリの版の下限: 実装の指示書

> 計画: doc/app_requires_version/plan.md (方針の節が正)。目的は RPG エディタのエンジンの切り出しの前に、
> 新しいゲームが古いエンジンの端末に入らないようにすること

## 作るもの

### family-mruby-apps (作業木 /home/kishima/fmrb/wt/apps-reqmin、ブランチ feature/requires-min、main から)
- `.app.toml` の `app_requires_min = { id = "x.y.z" }` を読む (tools/manifest.rb)。TOML のインラインテーブルを
  今の読み方が読めるか確かめ、読めなければ足す
- validate: 版の形、名前が `app_requires` にあること、一覧の依存の `app_version` が下限を満たすこと
- registry.json に `requires_min` (id → 版)、registry.tsv に新しい先頭の字の行 (計画の例は `Q`。今使われている字と
  重ならないものを選ぶ。直前のアプリの分)。3.5.3 の店が知らない字の行を読み飛ばすことをコードで確かめる
- selftest に誤りの例を足す。README の Dependencies に書く
- 公開リポジトリ: コメントは ASCII

### fmruby-core (本体の checkout、develop)
- main/ruby/default_app/appstore.app.rb: TSV の新しい行を読む。`install_plan` で、入っている依存の版が下限より古ければ
  その依存の更新を計画に入れる。詳細の「also installs」に「also updates X to v」を足す。一覧の依存が下限より古いときは
  導入を止めて理由を出す。版の比べ方は店にある既存の比べ方を使う
- doc/app-distribution/spec.md (TSV の行と toml の欄) を直す
- 店は Spinel (標準) で動く: 生成 C が型を絞れない書き方を避ける。mruby/picoruby に無いもの (Regexp 等) を使わない

## 止まる条件
- 3.5.3 の店が新しい行や欄で壊れると分かったとき
- 店の画面や操作が、依存の更新以外で変わる直し方しか無いとき
- 見立てと違う事実

## 確認
- apps: `rake` (selftest に足した例を含む)
- core: `rake regress` を流し、落ちたものだけ見る。店の場面の基準が変わるなら report に書いて別コミット
- 店の動き: sim か native で、依存の古い版が入っている状態から下限のあるアプリを入れ、依存が先に更新されること。
  手元の一覧 (registry を指す先) の作り方は spec.md と既存の試験を読む。画面の写しを 2 枚
- `ruby tools/...` で 3.5.3 の店の TSV の読み方に新しい行を食わせて落ちないこと (店のコードを 3.5.3 の版で読む)

## report
doc/app_requires_version/report.md: 書き方、TSV の字、古い店で確かめた方法、確認の結果、残件
