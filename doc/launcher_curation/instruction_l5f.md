# L5f の指示: Spinel のデスクトップの readdir の stat と、回収の決まり (プールの使い切り) を直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify。Spinel の fork は vendor/spinel | 2026-12-11

L5e (report/l5e.md) で 2 つの原因が分かった。**Retro の既定は Spinel のデスクトップ** (S3、プール 800 KB) なので、どちらも今の
既定の端末に効く (Retro で読み直しを続けると使い切って落ちるおそれ、Retro の読み直しも stat の分だけ遅い)。
ユーザは就寝中で、親が「できるところまで」を任されている (2026-12-11)。方針: Spinel の上流は丸ごと取り込まず要る変更だけ選ぶ。
ランタイム (lib/) は組み込み向けに fork で直してよい所として扱う。

## 1. readdir の stat (速さ)

fmrb_spinel_host.c の `hal_readdir` が `fmrb_hal_file_readdir` (項目ごとに stat) を通る。mruby の dir HAL と同じく名前だけを読む
経路 (例: file HAL に `fmrb_hal_file_readdir_name` を足す、esp32・linux・wasm の各実装) にする。`Dir#read` が名前しか返さないなら
動きは変わらない。size/mtime を使う呼び手があれば、その呼び手は今の経路のまま。sim で 1 回の読み直しの stat の回数 (L5e の数え方で
423 → 0) を示す。

## 2. 回収の決まり (プール)

L5e 4 章の C + B + 確保の失敗でやり直す、を fork (vendor/spinel のブランチ。今の SPINEL_PIN のコミットから `fmrb-ext-gc` などの
新しいブランチ) に入れ、import_from_fork.rb で components/fmrb_spinel_rt/spinel_rt に取り込み、SPINEL_PIN を更新する。
- `GC.start` を全部の回収に (上流 8ca9b2c475 を選んで取り込む。sp_nosched.c の `sp_gc_collect_request` にも)、その回は文字列も major に。
- 閾値と門をプールの大きさで頭打ち (`sp_instance_config` に `heap_limit`、fmrb_app_spawner.c からプールの大きさを渡す。
  L5e の案 B の pool/8 など、数は sim で決める)。
- 確保が失敗したら全部回収してやり直し、それでも足りなければ今までどおり out of memory (上流 991a15d8d7 の考え方)。
- **fork のブランチは push しない** (ユーザの指示語待ち)。コミットは fork のローカルに。SPINEL_PIN が push されていないコミットを指す
  ことを report に明記する。

## 受け入れ条件

- sim の Retro (既定) と Modern (TAB5、Spinel のデスクトップ。L5e の起こし方) で読み直し 30 回: 回収の後のプールが平ら、
  1 回の回収の最大と回収の回数 (L5e の表と同じ形)、読み直しの時間が悪くならない。
- ほかの Spinel のプログラム (カーネル・エディタ・raycast ほか) が動く: `rake regress`、`rake regress:screens` (エディタの 1 打鍵を含む)、
  `rake regress:run` (VM プール。変更の前と比べる)、`rake regress:size ONLY=s3,tab5` (内蔵 RAM が増えないこと。基準の更新は親)。
- 実機は使わない (P4-Nano は別のサブが使っている)。実機で確かめる手順を report に書く。

## 止まる条件・範囲

- 内蔵 RAM が増える。sdkconfig の変更が要る。ほかの Spinel のプログラムの動きが変わる (回帰が落ちて直せない)。
- 利用者から見た動きが変わる直しが要る。
- 触ってよい: vendor/spinel (新しいローカルブランチ)、components/fmrb_spinel_rt、fmrb_spinel_host.c、ファイルの HAL、
  main/app/fmrb_app_spawner.c、doc/launcher_curation・doc/spinel_aot の PR 台帳 (上流への PR の候補として 2 の直しを書く)。
- コミット: 英文 (`fix(spinel): ...`・`perf(spinel): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は doc/launcher_curation/report/l5f.md (常体)。終わったら build-linux を既定で作り直し、sim を止める。
