# M1 の指示: S3 の内蔵 RAM を 76 B 以上減らす (littlefs のメモリマップの分を打ち消す)

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/stack-s1、ブランチ ram/s3-mmap-offset (y8/patchify から) | 2026-12-11

S3C (report/s3c.md) で、S3 で `CONFIG_LITTLEFS_MMAP_PARTITION=y` を使うと、IDF の esp_partition_mmap が写像の管理の構造を
内蔵 RAM に置くので、空きが 76 B 減る (P4 はフォントの区画を先に写像しているので増えない)。
ユーザの決定 (2026-12-11): **S3 でもメモリマップを使い、内蔵 RAM を別の所で 76 B 以上減らして打ち消す**。

## やること

1. S3 (NARYAv3) の内蔵 RAM (DIRAM の静的な分と、起動後の空き) を食っている所から、動きを変えずに減らせる所を探す。
   - doc/reference/internal_ram_budget.md と、`idf.py size-components` (`rake regress:size` の json) の内蔵の大きい順。
   - 候補の例: 内蔵に置かなくてよい static の配列・テーブル (PSRAM や flash の rodata へ)、使っていない機能が内蔵に置く分、
     タスクのスタックの余り (fmrb_task: の Free が大きく余っているもの。実機の値は tmp/s3c/ のログにある)。
   - sdkconfig の変更が要る候補は、入れずに report に提案として書く (sdkconfig は提案のみ)。
2. 動きを変えない候補を入れて、S3 の内蔵の空きが、メモリマップ込みで 3.5.1 (S3C の「前」) 以上になること。
   見るのは `rake regress:size ONLY=narya_v3` の DIRAM と、静的に分かるなら起動後の空き (M1| の littlefs_mount の行と同じ段) の見込み。
   ほかの機種 (P4 の naryav4・tab5) でも増えないこと (`rake regress:size ONLY=naryav4,tab5,narya_v3`)。
3. タスクのスタックを削る場合は、実機で測った最悪の Free から十分な余り (目安 1 KB 以上) を残す。

## 確かめ

- `rake regress`。`rake regress:size ONLY=narya_v3,naryav4,tab5`。基準の更新は親。
- 実機は使わない (S3 はユーザが操作中で、シリアルの capture が動いている。焼かない・serial_* を呼ばない・board_power を呼ばない)。
  実機の確認は親が後でまとめて焼いて行う。sim・docker compose の sim も使わない。

## 止まる条件・範囲

- 動きが変わる減らし方しか無い。sdkconfig の変更が要る (提案にとどめる)。上流の submodule を直接直す必要がある (lib/upstream で)。
- コミット: 英文 (`perf(<場所>): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/m1.md (常体)。
  終わったら worktree の build/ を消す。用語: callback は「コールバック」。
