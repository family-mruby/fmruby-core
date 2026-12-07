# S1 指示: App Store でディレクトリつきのアプリを配る

計画と決定は plan.md (2026-12-07 ユーザ決定の 3 点)。これを実装する。

## やること

1. family-mruby-apps (tmp/family-mruby-apps、main から `feature/appstore-dirs` を切る):
   - registry.rb: `app_files` の `"dir/"` を中のファイル全部 (再帰、名前順、`.` 始まりは除く) に展開。
     sha256 の作り方 (名前・長さ・体の順) は変えない。既存エントリの値が変わらないこと。
   - validate.rb: ディレクトリ名の存在の確認、展開後のパスの検査 (`..`・絶対パス)。下のディレクトリの
     ファイルがあるのに `app_min_os` が無いか 3.4.0 より古いと落とす (版の値は定数 1 か所に)。
   - device.rb (device_push): 下のディレクトリの mkdir。消す (`remove`) ときは再帰で消す。
   - selftest にそれぞれの落ちる場合を足す。README の app_files の説明を足す (英語のみ、コメントは ASCII)。
2. fmruby-core (develop から `feature/appstore-dirs`):
   - appstore.app.rb: 取ったファイルを 1 つずつ `/app/usr/.<id>.part/<path>` に書く (途中のディレクトリを作る)。
     全部そろい sha256 が合ったら、古い `/app/usr/<id>` を退けて `.part` を rename、退けた物を再帰で消す。
     失敗したら `.part` を再帰で消す。店が開いたときに残っている `.part`・退けた物を消す。
     `remove_files` を再帰にする。`large_memory` の toml の書き足しは今どおり。
   - ブラウザ版の /app/usr でも同じに動くこと (File.rename・Dir の再帰が使えるか確かめる。無い所は報告)。
   - 試験: 下のディレクトリつきの見本 (試験用の registry と配り先) で sim の入れる・消す・失敗の場合。
     既存の appstore の試験・regress の場面の仕組みを読んで合わせる。

## 確かめること

- 直しのたびに `rake regress` (core)、`rake` (family-mruby-apps)。
- まとまりの終わりに sim で入れる・起動・消すを 1 回、途中で失敗させて `/app/usr/<id>` が前のままを 1 回。
  大きい合計のアプリ (店の VM プールより大きい) が入ること。ブラウザ版で入れる・消すを 1 回。
- `rake regress:run` で店の VM プールが増えていないか。

## 範囲

- 触ってよい: 上の 2 リポジトリの feature ブランチ。コミットまで。push・マージしない。
- 触らない: fmruby-graphics-audio、実機、ユーザの ~/fmrb/family-mruby-apps、worktree wt/ai-app-dev。
  関係のない未追跡物はコミットしない。

## 止まる条件

- 利用者から見た動きを決める必要が出たとき (上の決定の外。例: 入れ替えの途中で古い版が使えない時間が問題になる、
  店の画面の文言や操作が変わる)。
- File.rename・再帰の削除が端末のどこかで使えず、決定 2 の形が取れないとき。
- 内蔵 RAM が増えるとき。見立てと違う事実。

## report (report/s1.md)

直した物、仮置き場と入れ替えの流れ、試験と結果、VM プールの差、ブラウザ版の差、残件。
sim・ブラウザ版を使ったら止める。build は残さない。
