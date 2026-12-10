# R1 の指示: ランチャーの走査 (Reload) が実機で遅い原因を突き止める

> 対象: サブ (Opus) | 作業場所: worktree (S1 のもの /home/kishima/fmrb/wt/stack-s1 を使い回すか、新しく作る) | 2026-12-11

P4-Nano (NARYAv4) の mruby のデスクトップで、ランチャーの Reload は 3.4〜3.6 秒 (遠隔デスクトップの送りを開くと 4.6 秒)、
Spinel では 6.5 秒かかる (report/l5d.md)。sim では同じ処理が約 0.7 秒。ユーザの指示 (2026-12-11): **実機で遅すぎる。原因をちゃんと調べる**。
以前の調べ (doc/reference/boot_performance.md、2026-07-29、S3) は「ファイルの読み込みは約 1.2 秒で律速でない、残りは Ruby の解析
(gsub・文字列リテラルとの比較)」として直したが、今の P4 の内訳は測っていない。推測でなく実測で内訳を出す。

## やること

1. **内訳**: `rescan start` から `rescan done` までを、段 (分類ごとの Dir の列挙・.app.toml の open/read/close・解析・項目の Hash 作り・
   アイコンの存在確認と読み込み・並べ替え・索引のキャッシュの書き出し・アイコンのスプライトの作り直し・描き直し・update の間の待ち) に分け、
   それぞれの時間と回数を出す。ms より細かい時計が要るなら Machine.uptime_us (L5c で使った) か C の側の計測を一時に足す。
   boot_performance.md の `profile_scan_primitives` / `SCAN_PROFILE` が今も使えるなら使う。
2. **ファイルの単価を測り直す**: open・read・stat・readdir の 1 回の時間を P4 で (FMRB_FS_BENCH_ENABLED があれば)。7 月の S3 の数と比べる。
   ファイルの呼び出しがどのタスクで走るか (デスクトップのタスクで直接か、hw_proxy など別のタスクを通るか、待ち・優先度の影響)。
3. **待ち**: 走査は 1 update に 1 分類で、update の間隔と他のタスク (描画・遠隔の送り・WiFi) に CPU を取られている時間を分ける。
   コア 1 の占有 (CPU の使用率の計測があれば) も見る。
4. 7 月からの変化: 同じ走査が当時より遅くなっていないか (アプリの数・分類の数・追加された処理 (依存の判定 FmrbAppDeps、ストアのタブ、
   L2/L2b の変更) の分)。
5. 原因ごとに直し方の候補と見込みの効き目を書く (TOML の解析を C に移す案 (components/fmrb_toml)・索引を使う・走査をサービスへ移す案
   (doc/reference/task_priority.md) を含む)。**この段は調べが主**。小さく確実な直し (利用者から見た動きが変わらないもの) は入れて効き目を
   測ってよい。大きい直しは案にとどめる。

## 端末

- P4-Nano (USB ホスト PC の busid 3-2.3.4)。焼く前に busid とチップを確かめる。焼き方は `BUSID=3-2.3.4 rake flash:app_sync`。
  画面の操作は tab5_* (board: "naryav4")、ログは serial_start / serial_log。遠隔デスクトップの送りの影響を分けるため、送りを開かない計測を基本にする
  (Reload の操作は tab5_input で送れる。送りが要るのは画面の確認のときだけ)。音を出すアプリは起こさない。
- 最後に y8/patchify の既定のファーム (計測の差分なし) で焼き直して戻す。worktree の build/ は消す。

## 止まる条件・範囲

- 端末が上がらない・届かない状態が続く (まず board_power の cycle)。利用者から見た動きが変わる直しが要る。内蔵 RAM が増える。sdkconfig の変更が要る。
- 触ってよい: main/ruby/kernel/system_desktop*、ファイルの HAL (main の file 周り) の計測、doc/launcher_curation (report/r1.md)。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は doc/launcher_curation/report/r1.md (常体)、
  表 (段・時間・回数・単価) を必ず入れる。
