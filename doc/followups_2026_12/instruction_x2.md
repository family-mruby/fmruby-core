# X2 の指示書: スプライト・タイルマップ・追加のキャンバスの mrblib を、使うアプリだけが読む

> 計画: plan.md の 5。前の調べ: doc/desktop_vm_growth/report/m3.md

## 背景

838b4b4c・711d9f0e・3f00981e・49e85fc6 で、mruby のアプリが必ず読む picoruby-fmrb-app の mrblib (fmrb-sprite.rb・
fmrb-tilemap.rb ほか) と、生成される境界の関数が増え、VM ごとにコンパイル直後で +0.5〜0.8KB 増えた (M3)。
これらを使わないアプリ (大半) では、読まずに済ませたい (2026-12-18 ユーザ)。

## やること

1. いま全部のアプリが読んでいる mrblib と C のメソッドのうち、スプライト・タイルマップ・追加のキャンバスだけが使う部分を
   洗い出す。どのアプリ (flash/app、family-mruby-apps のアプリ) が使うかを数える (名前つきで報告に)
2. **既存のアプリを書き換えずに**、使うときだけ読む形にする。候補:
   - 定数を最初に参照したときに読む (const_missing 相当、Object の下の定数の参照で読む)
   - `FmrbGfx` などのメソッドを最初に呼んだときに読む
   - ほかに PicoRuby / mruby で使える方法
   読む中身は .mrb にして storage (や flash の表) に置くか、ファームに irep のまま持って VM に読ませるだけにするか、速さと
   大きさで選ぶ。Spinel の側 (fmrb_app_base_spinel.rb) は別の作りなので、変えなくて済むならそのまま
3. 確かめ:
   - 使わないアプリ (kamon・MML・Transfer など M3 の表のもの) の VM の量が M3 の前 (b5121f73 の基準) に戻ること
   - 使うアプリ (FlappyDemo・sprite_sheet の試し・rd_engine の star_well・タイルマップの試し) が前と同じに動くこと
     (ネイティブ版で起動して画面を見る。star_well は family-mruby-apps の作業木から)
   - 初めて使うときの読み込みの時間 (P4 の見込み)
   - `rake regress`、`rake regress:run` (基準の更新は別のコミット)、`rake regress:size` (内蔵 RAM +0)、`rake regress:screens` を 1 回

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない、lib/ を直したら `rake clean`)
- family-mruby-apps の作業木は読むだけ (動かす元)。実機は使わない。push しない

## 止まる条件

- 既存のアプリ (flash/app・family-mruby-apps) の書き換えが要る形しか無いとき (本数と名前を添えて返す)
- 定数が使えるようになる時期が変わって動きが変わるアプリがあるとき
- 内蔵 RAM が増えるとき、使うアプリの VM の量が前より増えるとき
- 3 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/followups_2026_12/report/x2.md。plan.md には触らない
- コミット: `perf(app): ...` など英語。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 文書・コミットに PC 固有の情報を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 親は試験を流し直さないので、流したものと結果を正確に書く
