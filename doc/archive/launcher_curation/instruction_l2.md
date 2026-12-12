# L2 の指示: ランチャーの分類のタブと、ストアの入口・削除

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

## 目的

像のアプリを絞り、ほかはストアから入れる形にした (L1)。ランチャーで「入っているものが見通せて、足りないものは
ストアへ」が分かるようにする。ランチャーは main/ruby/kernel/system_desktop/launcher.rb (Spinel のカーネル、
Retro・Modern 共通。冒頭の注釈に今の操作がある)。

## やること

1. **分類のタブ**: /app の下のフォルダ (game・tool・demo・basic・lua・python・c・rust・tinygo・zig・modern など) を
   分類にし、ランチャーの Window の上にタブを並べる。タブは「すべて」(今の並び) と、分類のいくつか (多すぎる
   言語のフォルダは「言語」にまとめるなど、見出しの数は Retro の 320x240 で 1 行に入る数に) と、
   「ストア」(/app/usr のストアから入れたアプリ) 。組み込みのアプリ (Launcher・Editor など) は「すべて」と
   「道具」(などふさわしい所) に出す。タブの切り替えはクリックと、キー (左右は今アイコンの選択に使っているので、
   Tab の今の役目 (メニュー) と衝突しないキーを選ぶ。案を report に書く)。最後に選んだタブは覚えなくてよい。
   日英の表記は FmrbI18n。
2. **ストアの入口**: 一覧の最後に「＋ストア」の項目を置き、選ぶと端末のストアのアプリを開く。
3. **ストアのアプリの削除**: /app/usr/<id>/ のアプリの右クリックのメニュー (キーの Tab でも開く) に「削除」を足す。
   確認を 1 回出してから消す (ストアのアプリの削除がストアの側に既にあるなら、それと同じ処理・同じ後始末を使う)。
   本体のアプリ (/app/usr の外) には出さない。消した後は一覧を読み直す。
4. 速さと RAM: 一覧はブートで 1 回走査してキャッシュする作り。タブの切り替えで走査し直さない。描画は見えている分だけ。
   VM プール・内蔵 RAM を KB 単位で増やさない (regress:run で前と比べる)。

## 確かめ

- `rake regress` (描画の記録が変わるなら、変化を report に書いて基準は別コミット)。
- sim の Retro と Modern で、タブの切り替え・ストアの入口・削除 (sim の /app/usr にストアのアプリを 1 本置いて消す) を
  画面で確かめる (sim_up / sim_input / sim_screenshot)。エディタを 1 回起動して 1 打鍵まで (標準構成の確認)。
- 最後に 1 回 `rake regress:run` と `rake regress:screens`。

## 止まる条件

- 今ある操作 (矢印・Enter・Tab のメニュー・D・F5・Esc・右クリック・Linux の項目) を変える必要が出たとき
  (仕様の変更はユーザが決める。キーの割り当ての案は止まって返してよい)。
- ストアのアプリ (端末の店) の仕様を変える必要が出たとき。

## 範囲

- fmruby-core: launcher.rb とその周り (desktop_common・I18n・sig)、doc/launcher_curation/report/l2.md。
- コミット: y8/patchify へ、英文 (`feat(launcher): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
- 別のサブが family-mruby-apps の worktree で道具を作っている (sim・実機は使わない)。fmruby-core の flash/app の
  コメントを直すコミットが同じブランチに入ることがあるので、コミットのときは自分のファイルだけ add する。
