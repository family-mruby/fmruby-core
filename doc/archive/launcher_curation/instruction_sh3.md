# SH3 の指示: S3 でシェルの VM プールが起動直後から埋まる件を調べて直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

S3C の続きで、ユーザが S3 (NARYAv3、4a4eb641 のファーム) でシェルを開いて `cat /app/game/shooter.app.rb` を打つと応えなくなった。
シリアルのログ (USB ホスト PC の capture、serial_log で読める。13:34〜13:36) では:
- アプリの VM プールは S3 で 532 KB (fmrb_mem_config.h の FMRB_MEM_POOL_SIZE_USER_APP)。シェルは spawn の 3 秒後に
  Used 542,704 / 544,768 B (99%)、Largest 1,816 B。`ls` は通り、cat の後はプールの値が止まったまま (task が NoMemoryError で黙って
  終わった見込み。SH1 の残り「StandardError 以外の例外で shell_task が終わると黙る」と同じ形)。
- 以前の P4 のログではシェルは 353 KB。

ユーザの決定 (2026-12-11): S3 を使って調べてよい。

## やること

1. **前からか、最近か**: S3 に 3.5.1 のファーム (リリースの添付、または v3.5.1 のタグから組む。storage は焼かない app_only) を焼き、
   シェルを開いて (画面の操作は Retro では遠隔でできない。startup_app で起動する方法が S3C にある) 起動直後と ls の後のプールの値を取る。
   今のファーム (y8/patchify の HEAD) でも同じ条件で取る。
2. 増えていれば、どこで増えたかをさかのぼって探す (二分探索。ビルドは同じ構成で。比べるのは同じ測り方の値)。
   前から同じなら、シェルの何が 500 KB を使っているかを調べる (読み込む irep・履歴・フォント・gem など。sim は 64 ビットで値が違うので
   実機の値で判断)。
3. 直す: 動きを変えずにシェルの使う量を減らす。仕様の変わる案 (履歴の行数を減らす等) は止まって返す。
   直した後、S3 でシェルを開き、`cat /help/en.md`・`less /help/en.md` (G・PgUp・q) の後も `pwd` に応えることを確かめる
   (操作は startup_app と、シェルに打つ手段が無ければ止まってユーザに手順を渡す)。
4. シェルのタスクが例外で終わったときに黙らないようにする案 (ログと画面に出す) を report に書く。mruby のアプリの土台
   (lib/gems/picoruby-fmrb-app) を直す必要があるなら、実装せずに案だけ書く (親がユーザに諮る)。シェルの Ruby の中で
   shell_task を rescue Exception で包んでログに出すだけで済むなら、それは入れてよい。

## 端末と範囲

- S3 (busid 3-2.3.2)。焼く前に busid と `Chip is ESP32-S3`。/home の控えは済み
  (~/asterism_keys/devices/naryav3-c4823c/home_backup_serial_20261211-131211/)。storage は焼かない (app_only)。
  serial の capture は動いている (serial_log で読む。止めない)。音を出すアプリは起こさない。
- 別のサブ (M1) が worktree /home/kishima/fmrb/wt/stack-s1 で S3 の内蔵 RAM を減らしている (ビルドだけ)。そこには触らない。
- 最後に S3 を y8/patchify の HEAD (直しを入れたもの) のファームにしておく。startup_app を使ったら元に戻す。
- 止まる: 仕様が変わる直ししか無い、内蔵 RAM が増える、端末が上がらない、画面の操作が要る。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/sh3.md (常体)。
  用語: callback は「コールバック」。
