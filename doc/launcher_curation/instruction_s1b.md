# S1b の指示: _spin の直し (S1) の影響の確認と、範囲の狭い別案との比べ

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

S1 (report/s1.md、d8d4f042、y8/patchify に取り込み済み) は、mruby のアプリの土台 (lib/gems/picoruby-fmrb-app の app.c と
fmrb-app.rb) の `_spin` がコールバックを C から呼ばず、`_spin_wait` で Ruby から呼ぶ形に変えた。すべての mruby のアプリのメッセージの
受け方が変わる。ユーザ (2026-12-11): 差し戻しは不要だが、影響をもっと確認したい。範囲の狭い直しと比べてから残すかを決める。
親の確認では rake regress・regress:screens は全部通り、regress:run の失敗は S1 より前からのデスクトップの +13.4 KB (L2/L2b) だけ。

## 1. 影響の確認 (sim。実機は別のサブが使っている)

- `rake regress:live` (ゲームホスト・歩数・MIDI・音)。
- コールバックの途中に別の Task が走るようになった点: シェル (shell_task) で打鍵・長い出力・Ctrl-C、services の通知音 (wake_in と
  request_early_update)、サンドボックスの require を使うアプリ。前のビルド (S1 の前、`git stash` か worktree) と同じ操作で比べ、
  動きの違いを探す。
- 入力の多いとき: sim でマウスの移動を大量に注入し (sim_input の move を数百)、デスクトップと mruby のアプリの CPU・`hid_lat`
  (出ていれば)・取りこぼしを前のビルドと比べる。
- checkpoint: doc/checkpoint の試験 (host・sim にあるもの) を流し、待ちの途中 (ivar に期限がある間) の保存・復元が正しいか。
- on_control の中の require が止まらなくなったか (動きの変化として記録するだけ。services の後回しは変えない)。
- ストアのアプリ (family-mruby-apps。**/home/kishima/fmrb/family-mruby-apps はユーザの checkout なので読むだけ、git 操作をしない**)
  と flash/app 全部で `_spin`・`_spin_wait`・`@_spin_arg`・`@_spin_until`・main_loop の上書きを grep する。

## 2. 範囲の狭い別案と比べる (調べと見積もり。コードは試してよいが、コミットはしない)

- A. ランチャーのタブを押したときに `gfx_sync_file_raw` がアイコンのファイルを読んで CRC を計算している理由を調べ、要らないなら
  やめる・覚えておく・on_update に回す。デスクトップの Ruby だけで済むか。
- B. 12-08 の mruby の追従で `mrb_vm_exec` のフレームが 2,704 → 3,712 B になった原因 (上流の vm.c のどの変更・どの局所) を
  -fstack-usage と差分で突き止め、lib/upstream の差し込みで戻せるか。
- 各案で、S1 の前の土台に戻したときのスタックの最小の空きの見込み (フレームの数から計算。実機で測るのは後で親が決める)。

## 受け入れ・止まる条件

- report に: 1 の各項目の結果 (違いが出たか)、2 の各案の効き目の見込みと範囲、S1 を残す・替える判断の材料。
- 止まる: 動きの違い (不具合) が見つかったら、直さずに report に書いて返す。内蔵 RAM・sdkconfig に関わる変更が要る。
- コミットは report だけ (doc/launcher_curation/report/s1b.md、常体、英文のコミット、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>)。
  push しない。終わったら build-linux を既定で作り直し、sim を止める。
