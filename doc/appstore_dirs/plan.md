# App Store でディレクトリつきのアプリを配る

> 状態: 進行中 | 更新: 2026-12-07 | S1 済 (feature/appstore-dirs、family-mruby-apps の道具は main に公開)。3.4.0 で端末へ

## 目的

大きなアプリ (素材や複数のソースを下のディレクトリに分けたもの) を App Store で配れるようにする。

## 今の作り (2026-12-07 に読んだ結果)

- 店の道具 (family-mruby-apps tools/validate.rb・registry.rb) は `app_files` の `assets/a.png` を通す
  (`..` と `/` 始まりだけ断る)。registry の `files` にもそのまま載る。
- 端末の店 (main/ruby/default_app/appstore.app.rb):
  - `finish_install` は `/app/usr/<id>/` しか作らないので、下のディレクトリのファイルは書けない。
  - `remove_files` は 1 段しか消さない。
  - 全ファイルを取ってから書く (半端なアプリを残さないため)。体を全部店の VM に持つので、アプリの大きさが
    店の VM プールで頭打ち。
- device_push (family-mruby-apps tools/fmrb_dev/device.rb) も `/app/usr/<id>` しか mkdir しない。

## 方針 (2026-12-07 ユーザ決定)

1. **`app_files` にディレクトリ名も書ける**: `"assets/"` (末尾 `/`) と書くと、registry.rb が中のファイルを
   全部 (下の段も、名前順に) 展開して `files` に載せる。端末が受け取る一覧はファイルの並びのまま。
2. **届いた順に仮置き場へ書く**: 1 ファイルずつ `/app/usr/.<id>.part/` に書き、全体の sha256 が合ったら
   古い版と入れ替える (File.rename)。合わなければ仮置き場を消す。半端なアプリを残さない性質はそのまま、
   メモリは 1 ファイル分。電源断などで残った仮置き場は店が次に開いたときに消す。
3. **古いファームは min_os で断る**: 下のディレクトリのファイルを持つアプリは、`app_min_os` が対応した
   ファームの版以上でないと validate が通さない。古い店は今ある「要 <版> 以降」の印で入れる操作を断る。
   3.2.x 以前の店は min_os を知らず、途中まで書いて壊れたアプリが残る。これは手当てしない (2026-12-07
   ユーザ決定。使う人は少ない前提、店から消せば片付く)。

## スコープ

- fmruby-core: appstore.app.rb (入れる・消す・仮置き場・入れ替え)、試験。ESP32・Linux・ブラウザ版。
- family-mruby-apps: validate.rb・registry.rb (ディレクトリの展開・min_os の強制)、device_push
  (下のディレクトリの mkdir、消すときの再帰)、selftest、README の app_files の説明。
- 範囲外: 1 ファイルの大きさの上限 (1 回の取得は体を丸ごと持つ)。要れば別の段で。

## 受け入れ条件

- 下のディレクトリを持つ見本のアプリが店から入り、起動し、消すとディレクトリごと消える (sim・ブラウザ版)。
- 途中で失敗 (取得失敗・sha256 不一致) しても `/app/usr/<id>/` は前の状態のまま、仮置き場は残らない。
- 店の VM プールより大きい合計のアプリが入る (1 ファイルずつ書いていることを確認)。
- 古い min_os のまま下のディレクトリを使うと validate が落ちる。
- 既存のアプリの入れ方・registry の形は変わらない (既存のエントリの sha256 が変わらない)。

## 結果

- S1 (2026-12-07、report/s1.md): 道具 (family-mruby-apps 14e57a7・f1ee5d4、main に push 済) と店
  (fmruby-core e7c173de・968587e3)。sim とブラウザ版で 1.93 MB のアプリが入る (店のプール 1536 KB)。

## 未確定事項

- 対応したファームの版 (3.4.0 の見込み。FMRB_OS_VERSION はリリースのときに上げる)。
- 1 ファイルの大きさの上限: 取得の途中で体の約 3 倍を持つ (sim で 400 KB の 1 ファイルが NoMemoryError)。
  Retro の店のプールでは 1 ファイル 100〜300 KB ほどが目安。分けて取るか、validate で上限を出すか。
- 実機 (littlefs) でのディレクトリの rename は未確認 (転送アプリは同じことを実機でしている)。
