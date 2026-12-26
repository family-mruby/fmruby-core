# 指示書 F2: 左に場所の欄 (段 3)

> 状態: 計画済 | 更新: 2026-12-26 | plan.md の段 3 を実装する

動きは plan.md の段 3 の表が正。

## 先に読むもの

- fmruby-core/CLAUDE.md、直下の CLAUDE.md と doc/agent_workflow.md
- doc/file_selector/report/f1.md (前回の罠: Spinel の最後の分岐、合成の領域の数、Retro で描けるのは 224 行)
- main/ruby/kernel/system_desktop/: file_manager.rb、file_selector.rb、desktop_common.rb、panels.rb、i18n.rb と、system_desktop.app.rb・system_desktop_keys.app.rb
- doc/spinel_aot/ruby_writing_constraints.md

## 注意

- 欄の並び・描画・押した行の判定・今の場所の判定は 1 か所 (desktop_common.rb など) に書き、両方の画面から使う。両方が同時に開くことがあるので、部品の状態を共有して壊さない
- 一覧の位置が右へずれる。描画だけでなく、押した行・右クリック・選んだ行の塗り・名前の幅・見出し・コピー中の表示・スクロールの範囲を全部合わせる。欄の上のクリックで一覧の行やメニューが反応しないこと
- File Manager のコピー中・右クリックのメニュー・Linux のメニューが出ている間の動きは今までの決まりに合わせる
- `..` が無くなって行番号を当てにしている所 (test/regress/screens/50_file_manager.rb の「下を 2 回」、コンポジタの試験など) を grep で探して直す
- 数字キーは、今の文字のキー (E・C・V・L・S) と同じ所で扱う。SD が無いときの 5 は何もしない
- 言葉は i18n に足す。英語と日本語の両方で欄に収まること
- main/ruby/kernel/mrb/ の `*_combined.rb` は生成物。直接直さない

## 確認

- 直しのたびは `rake regress` だけ。終わりに `rake regress:screens`・`regress:run`・`regress:size` を 1 回ずつ、**1 つずつ順に** (同時に流すと準備がぶつかって両方失敗する)
- 描画の記録に、File Manager の場所の欄 (ホームの中、ルート、SD あり) の場面を足す。描画の記録の基準の更新は、変化を report に書いて別コミットにする。run・size・screens の基準は更新しない (親がする)
- 画面を撮って見る: ネイティブ版 426x240 と 640x360、Retro の sim、キーだけのデスクトップ。それぞれ両方の画面を日本語と英語で (ネイティブ版の 1 つで英語を見れば、ほかは日本語だけでよい)
- 画面で操作する: 欄の全部の行、数字キー、右クリックが正しい行に当たること、保存と新しいフォルダ
- 固まったら、起動し直す前に gdb を当てる (直下の doc/verification/sim_hang_gdb.md)

## 触ってよい範囲

上のファイル、test/・tools/regress の場面、doc/file_selector/report。ブランチ `dev/file-places` にコミットまで。push しない。
submodule 2 つの変更の印は人の物なので、触らずコミットにも入れない。`git add -A` を使わない。ESP32 の端末には触らない。

## 止まる条件

plan.md の表に無い動きの変更が要る、内蔵 RAM・sdkconfig・submodule の変更が要る、Retro で名前の欄が 15 文字より狭くなる、見立てと食い違う事実が出た。止まって report に書いて返す。

## report (report/f2.md)

変えた所、一覧に見える行数と名前の幅の前後 (画面の大きさごと)、デスクトップの VM の増え、見立てと違った点、撤回した仮説、残件、画面の写しの場所 (リポジトリに入れない)。手元の情報 (IP・ホスト名・ホームのパス) を書かない。

## 後片付け

自分で起こした sim・ネイティブ版だけを落とす。`build/` は今 NARYAv4 用。別の機種のまま残したら report に書く。
