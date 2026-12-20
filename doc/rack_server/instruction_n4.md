# N4 の指示書: 端末の上で gem を入れる (ストアと shell)

## 前提

- N3 (report/n3.md): gem は root の下に `NAME-VERSION/{lib/, gem.json, ライセンス}`。root は `/mnt/sd/lib/ruby/gems` (SD) →
  `/home/lib/ruby/gems` (内蔵) の順に require が探す (lib/gems/picoruby-fmrb-const の __require_more_paths)。PC から書く道具は
  tools/fmrb_sd_gems.rb (gems は fmruby-web の web/gems.json の版と sha256 で固定、`--mrb` で .mrb も)
- ストア: main/ruby/default_app/appstore.app.rb。一覧は family-mruby-apps (DEFAULT_BASE)、ほかの一覧は /home/appstore_sources.txt、
  依存 (requires) の解決、ディレクトリつきのアプリ (doc/appstore_dirs)、入れる先を SD にする構想 (doc/store_on_sd、まだ実装なし)
- shell: main/ruby/default_app/shell/ (コマンドは shell_commands.rb)
- ユーザの決定 (2026-12-20): ストアからも shell からも入れられる。入れる先は選べる。既定は SD があれば SD、無ければ内蔵。
  内蔵は空きを先に確かめ、足りなければ入れない。依存は一緒に入る

## やること

1. **一覧の形**: gem を「品」として一覧に載せる形を決める。アプリと同じ一覧に種類 (例 `kind = "gem"`) で混ぜるか、gem だけの一覧に
   するかは、今のストアの一覧の形と道具 (family-mruby-apps の registry とそれを作る道具) を読んで、変更が小さい方を選び report に理由を書く。
   各品は名前・版・依存 (needs)・ライセンス・ファイルの一覧と sha256 (.mrb を含む) を持つ。中身は展開済み (端末で tar・gzip を開かない)
2. **一覧と中身を作る道具** (PC): tools/fmrb_sd_gems.rb を広げるか隣に作り、gems.json の固定どおりの gem から一覧と中身のフォルダを書く。
   ライセンスの確かめは fmruby-web の web/gems.rb と同じ。**公式の一覧 (family-mruby-apps) には書かない・push しない**
3. **端末で入れる部分**を 1 つ作り、ストアと shell の両方がそれを呼ぶ: 依存を含めて取り、sha256 を確かめ、`NAME-VERSION/` を一時の名前で書いてから
   置き換える (途中で切れても半端な gem が見えない)。入れる先は SD / 内蔵 (上の既定)。一覧・削除・入れた gem の版の表示も
4. **ストア**: gem の品を出す (分類かタブ。今の画面の作りに合わせて)。入れるときに入れる先を選べる (SD が無ければ出さない)。
   入れた gem の削除。アプリの依存 (requires) に gem を書けるかは、要るなら report で提案だけ
5. **shell**: `gem list` (入れたもの、入れる先つき)、`gem install NAME [--to sd|internal]`、`gem remove NAME`、`gem search [語]` (一覧から)

## 確認

- sim で、PC に立てた HTTP サーバ (道具で作った一覧) を /home/appstore_sources.txt に書いて、ストアと shell の両方から sinatra を入れ、
  依存の 9 本が入ること、wiki の見本 (flash/app/web/wiki) が `compare.rb --app wiki` で 13/13 同じになること、削除できること。
  途中で切った (サーバを止めた) ときに半端な gem が残らないこと。sim の SD の場所は N3 の report を見る
- 内蔵が足りないときに入れないこと (空きの判定)
- `rake regress`、ストアと shell の画面に触るので `rake regress:screens`、内蔵 RAM に触れていないことを `rake regress:size`
- `FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 rake build:esp32` (焼かない。実機は親が確かめる)

## 止まる条件

- 今のストアの一覧の形・アプリの入れ方・既存のアプリの動きを変える必要が出たとき (既存の一覧が読めなくなる、など)
- 公式の一覧 (family-mruby-apps) やその道具を変える必要が出たとき (提案を report に書いて止まる)
- 内蔵 RAM が増えるとき
- 利用者から見た動きを変える直し方を選ぶ必要が出たとき、範囲外の変更が要ると分かったとき
- 止まったら report (report/n4.md) に状況を書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。family-mruby-apps (~/fmrb/family-mruby-apps) は読むだけで編集しない。コミットはファイル名を指定し、
  規約どおり (fmruby-core/CLAUDE.md)。push しない。`rake clean_all` はしない。lib/ を直したら `rake clean`
- 公開リポジトリのコードのコメントは ASCII だけ。PC 固有の値 (IP・ホスト名・手元のパス) を書かない
- 実機 (シリアル・flash・WiFi・board_power) は使わない
- report (report/n4.md): 決めた形と理由、変えたこと、測った数 (入れる時間)、見立てと違った点、残件
