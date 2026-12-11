# VM1 の指示: mruby の VM の MRB_FLATTEN を外したときの速さを P4-Nano で測る

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/stack-s1、ブランチ vm/flatten-b (y8/patchify から) | 2026-12-11

S1b (report/s1b.md 6 章・別案 B) で、12-08 の mruby の追従で `mrb_vm_exec` のフレームが 2,704 → 3,728 B に増えた主因は、上流が
vm.c で `MRB_FLATTEN` (`__attribute__((flatten))`) を `mrb_vm_exec` に戻したこと、と分かった。空にすると 2,688 B・.text −11.5 KB。
ユーザの決定 (2026-12-11): **S1 は残す。B は速さを測ってから決める**。

## やること

1. lib/upstream の mruby の差し込み (mruby-core.patch など、vm.c に当たる所。上流の submodule は直接直さない) で
   `MRB_FLATTEN` を空にする版を作る。
2. 速さを測る。`MRB_FLATTEN` ありとなしを**同じコミットのビルド同士**で比べる。
   - P4-Nano で、mruby の VM の負荷の典型 (ループ・メソッド呼び出し・ブロック・文字列・Hash・配列) の小さいベンチマークのアプリを
     (/home か /app/test に置き、終わったら消す) 時間で測る。既にあるベンチマーク (fmruby-core の test や tools、doc/reference の
     速さの計測) があれば使う。各 5 回以上の中央値。
   - 実用の操作: デスクトップの Reload・ランチャーの開閉・ファイルマネージャー (R1・R2 の道具 tmp/r1/・tmp/r2/ がこの worktree にある)。
   - ホストで命令数を比べられるなら (同じ vm.c を P4 の構成でなく host で -O2 で組み、callgrind などで命令数) 補助として。
3. スタック: P4-Nano のデスクトップの最小の空き (S1 の後 4,856 B) が `MRB_FLATTEN` なしで何 B になるか。
4. 大きさ: `rake regress:size ONLY=naryav4` (と S3 の narya_v3、ビルドだけ) で flash と内蔵 RAM。

## 判断の材料

report に: 遅くなる割合 (ベンチマークごと・実用の操作ごと)、スタックの増え方、flash の減り方。入れるかはユーザが決めるので、
**コミットは report だけ**。`MRB_FLATTEN` を空にする差し込みは差分 (tmp/vm1/) として残す。

## 端末と範囲

- P4-Nano (busid 3-2.3.4)。焼く前に busid と `Chip is ESP32-P4`。焼き方は本体の checkout の
  `tools/fmrb_remote_usb.rb flash 3-2.3.4 --build <worktree>/build --app-only` (R1・R2 と同じ)。音を出すアプリは起こさない (mute してよい、最後に戻す)。
- 本体の checkout は別のサブ (SH1、sim) が使う。sim・docker compose・本体でのビルドと編集はしない。
- 最後に P4-Nano を y8/patchify の既定 (`MRB_FLATTEN` あり、計測なし) のファームに戻す。worktree の build/ を消す。
- 止まる: 端末が上がらない、内蔵 RAM が増える、sdkconfig の変更が要る。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は doc/launcher_curation/report/vm1.md (常体)。
  用語: callback は「コールバック」。
