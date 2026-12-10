# L5c の指示: Spinel のデスクトップの回収の止まりを調べて直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

L5b (report/l5b.md) で、Spinel のデスクトップはランチャーの読み直しの 5〜7 回に 1 回、+330〜440 ms 止まった (sim。
プールが −258〜−396 KB 減る回 = 大きい回収。mruby は 0 回)。ユーザの決定 (2026-12-10): **止まりを先に調べて直し、
その後に実機で mruby と比べて Modern の切り替えを決める**。ユーザの見立て: GC.step が効かず、溜まったゴミがまとめて
回収されるせいではないか。

## 調べること

1. 見立ての確かめ: Spinel の回収の起こり方 (vendor/spinel/lib/sp_alloc.c の閾値。回収の後の生きている量の 2 倍で次の回収、
   文字列の世代別)、Spinel での GC.step・GC.start の中身 (何もしない／全部回収)、system_desktop.app.rb の 64% で
   GC.step を 40 ms 回す所と 70% の GC.start (Spinel ではプールの使用量の数え方が違う)。止まった回にどれが動いたかを
   ログ (SP_GC_PH などの計測の口があれば) で突き止める。止まりの内訳 (mark・sweep・PSRAM の量) を出す。
2. 読み直しが何をどれだけ確保しているか (ゴミの出どころ)。
3. 直し方の候補と効き目 (sim で、読み直し 20 回の止まりの回数と最大):
   - デスクトップの側: Spinel で空回りする GC.step の 40 ms をやめる (エンジンで分けるか、Spinel では GC.step を呼ばない)。
     読み直しなど区切りのよい所 (利用者が待っている所) で回収する。ゴミを減らす。
   - Spinel のランタイムの側 (vendor/spinel は submodule なので直接は触らない。直すなら lib/upstream の patch の形、または
     上流の PR 候補として doc/spinel_aot の PR 台帳に書く): 閾値の決め方、GC.step で少しずつ回収できるか。

## 受け入れ条件

- sim の Modern (`FMRB_HW_TARGET=TAB5`。sim_up は .env の機種で照合するので L5b と同じく
  `tools/dev_run_check.sh --keep` で起こす) で、Spinel のデスクトップの読み直し 20 回で 200 ms を超える止まりが 0 回、
  または原因と、直すのに要るもの (仕様の変更・上流の変更) が report に書けていること。
- 直したら mruby のデスクトップ (Retro・Modern) で動きが変わらない。`rake regress`、`rake regress:screens` (最後に 1 回)。
- 切り替え自体 (tmp/l5b/l5b_switch.patch) は当ててよいが、**コミットしない**。調べのために当てたら最後に戻す。

## 止まる条件・範囲

- 利用者から見た動きが変わる直し (回収のために画面を止める・読み直しを遅らせるなど) を選ぶ必要が出たとき。
- 内蔵 RAM が増える。sdkconfig の変更が要る。
- 触ってよい: main/ruby/kernel/system_desktop*、lib/upstream (Spinel の patch)、doc/launcher_curation・doc/spinel_aot の PR 台帳。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
  report は doc/launcher_curation/report/l5c.md (常体)。終わったら build-linux を既定 (Retro) で作り直し、sim を止める。
