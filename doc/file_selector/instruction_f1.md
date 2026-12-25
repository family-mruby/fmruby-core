# 指示書 F1: ファイル選択の段 1・段 2

> 状態: 計画済 | 更新: 2026-12-25 | plan.md の段 1 と段 2 を続けて実装する

動きは plan.md の表が正。段 1 が通ってからコミットし、続けて段 2 をする。

## 先に読むもの

- fmruby-core/CLAUDE.md、直下の doc/agent_workflow.md
- main/ruby/kernel/system_desktop/: file_selector.rb、file_manager.rb、confirm_dialog.rb (`open_local_confirm_dialog`)、panels.rb、kernel_messages.rb、i18n.rb
- main/ruby/kernel/system_desktop.app.rb と system_desktop_keys.app.rb (両方が FileSelectorMixin を使う。キーの側は確認を下の 1 行に出す)
- main/ruby/kernel/fmrb_kernel.rb の "file_select" と "file_select_result"、lib/gems/picoruby-fmrb-app/mrblib/fmrb-app-common.rb の `request_file_select`、sig/fmrb_app.rbs
- doc/spinel_aot/ruby_writing_constraints.md (デスクトップもエディタも Spinel で作られる構成がある)

## 注意

- 足した引数はカーネルを通ってデスクトップへ届く。カーネルは頼んだアプリの名前も添える (前回の場所をアプリごとに覚えるため)
- 上書きの確認は、ファイル選択が出たままその上に出る。キーの向き先と、全画面のアプリを脇によけている状態 (`@file_select_unpark`) を壊さない
- 画像ビューアは、画像を開いていないときに `dir: "/home"` を渡している。前回の場所が効くように、そのときは渡さない
- 幅の計算は、今ある字の幅の部品を使う。新しく作る前に探す
- lib/ と sig を直したら `rake clean` してからビルドする。sig には両言語で説明を足す
- family-mruby-apps の video_play は別のリポジトリなので触らない (残件に書く)

## 確認

- 直しのたびは `rake regress` だけ。段 2 の終わりに `rake regress:screens` と `rake regress:run` を 1 回ずつ、`rake regress:size` を 1 回
- ネイティブ版と Retro の sim で実際に操作し、画面を撮る。上書きの確認は、No で元の中身が残り、Yes で変わることをファイルの中身で確認する
- 全画面のアプリから開いたときに、選んだ後で全画面に戻ることを 1 回
- 音の出るアプリは先にミュートする

## 触ってよい範囲

fmruby-core の上のファイルと、段 2 の表のアプリ、test/・tools/regress の場面、sig/、doc/file_selector/report。
ブランチ `dev/file-selector`。push しない。
次の物は触らず、コミットにも入れない: submodule 2 つの変更の印、doc/lazy_gem_init/plan.md と doc/README.md の未コミットの変更 (親の物)。`git add -A` を使わない。

## 止まる条件

plan.md の表に無い動きの変更が要る、今のアプリが書き換えなしで動かなくなる、内蔵 RAM・sdkconfig・submodule の変更が要る、見立てと食い違う事実が出た。止まって report に書いて返す。

## report (report/f1.md)

変えた所、画面の写しの置き場所 (リポジトリには入れない)、デスクトップの VM の増え (前後)、フォルダを開く時間に響く変更の有無、見立てと違った点、撤回した仮説、残件。手元の情報 (IP・ホスト名・ホームのパス) を書かない。

## 後片付け

自分で起こした sim・ネイティブ版だけを落とす。`build/` を ESP32 の別の機種のまま残したら report に書く。
