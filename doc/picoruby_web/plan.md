# PicoRuby で、ブラウザだけで完結する環境

> 状態: 計画済 | 更新: 2026-12-16 | PicoRuby.wasm + Funicular で、CRuby で書いた道具をブラウザだけで動かす環境を作る。最初の実物は RPG エディタ。W0 (下見) から

## 目的

PicoRuby だけで、**ブラウザの中で完結する環境**を用意する。サーバを持たず、ファイルは使う人の PC のフォルダに置いたまま、
DOM の画面を持つ Ruby のアプリがブラウザだけで動く。

最初の実物は RPG エディタ (family-mruby-apps の tools/rpg_editor、Ruby の中身 約 7,300 行 + JS の画面 約 4,900 行)。
今は手元で動く CRuby のサーバで、これを**同じ中身のまま**ブラウザだけで動かせたら、環境ができたことの証明にする。

Family mruby のブラウザ版 (doc/wasm) が「端末の機械をまるごとブラウザで動かす物」なのに対し、こちらは「DOM の画面を
持つ PicoRuby のアプリをブラウザで動かす物」。Worker の使い方やフォルダの扱いなど、ブラウザ版で解いたやり方は写す。

## 方針

- **ruby.wasm は使わない**。VM は PicoRuby.wasm (VM は mruby) だけ
- **画面は Funicular を前提にする**。足りない所は Funicular を拡張する
- **CRuby に寄せる**: 中身を CRuby と PicoRuby の両方で動かすため、PicoRuby の側の gem を CRuby に寄せることは厭わない。
  中身のコードは 1 つにし、試験を両方の VM で流して互換を守る
- **環境の部品とアプリの部品を分ける**: 「ほかのアプリでも要るか」で決め、要るなら環境 (PicoRuby の gem・Funicular の
  拡張) へ、エディタだけの事情ならエディタへ置く
- **上流には出さない**。fork もしない。上流の PicoRuby と Funicular は変えずに、fmruby-core の今の仕組み
  (`rake setup` の `setup_patch` と `setup_copy`、lib/upstream/) で差分を載せ、新しい部品は自分の gem として lib/gems/ に置く。
  Funicular の中心を何か所も書き換える必要が出たら、そのときに fork を考え直す
- **環境の開発は fmruby-core で行う** (2026-12-16 決定)。PicoRuby の木・gem の組み合わせ・Funicular・ブラウザ用の
  picoruby.wasm の生成はここに置く。Funicular は PicoRuby の木の submodule (`mrbgems/picoruby-funicular`) を初期化して、
  PicoRuby が決めているコミットのものを使う (fmruby-core が PicoRuby を追従すると一緒に進む)。初期化は `rake setup` に
  載せ、手で行わない。エディタ (アプリ) は family-mruby-apps に置いたまま
- **重い処理は Worker**: 中身の VM は Web Worker で動かし、画面の VM (Funicular) とはメッセージでつなぐ。今のエディタの
  画面と中身の境目 (`api()` の JSON) をそのままメッセージにする

## 下見で分かっていること (2026-12-16)

読むだけの調べの結果。数は概数。

- picoruby.wasm の VM は mruby (`PICORB_VM_MRUBY`、`MRB_UTF8_STRING`)。gem は stdlib・mruby-posix・funicular・json など
- エディタの中身の試験を全部流して集めた組み込みメソッド 413 組は、mruby に全部ある。エディタの全ファイルは mruby の
  Prism ベースのコンパイラで通る
- 足りないもの:
  - **Struct・Set・strftime・Digest など**: ビルドの設定に gem を足せば入る
  - **正規表現**: picoruby-wasm は JS の RegExp に渡す自前の `regexp.c` を必ず組み込む (`\A` `\z`・`scan`・`$1`・名前付き
    の取り出しが無い)。mruby-regexp に切り替える差分が要る。mruby-regexp でエディタの書き換えの規則などを動かし、
    CRuby と出力がバイト単位で一致することは確かめた
  - **Prism の構文木の API**: picoruby-prism は [WIP] で、Ruby からノードと位置をたどる API が無い。エディタはノード約 58 種、
    Location の 4 つ、Visitor、`compact_child_nodes` を使う。libprism (2.1.0) は mruby-compiler に入っている
  - **FileUtils・StringScanner・Zlib.crc32 など**: 40〜80 行ほどの差し替え
  - **別のプロセス**: エディタは `Open3` で別の ruby を 11 か所で起こしている (焼く処理・エンジンでの確かめ)
- 中身の共有の見込み: そのまま・小さな差し替えで 約 60%、境目の作り直しで 約 23%、手元専用 (HTTP・docker・端末・git) 約 15%
- Funicular (上流 github.com/picoruby/funicular、mrblib 約 13,000 行) には `ref:` で DOM の要素を受け取る口、
  `component_mounted` などの呼び出し、JS との受け渡し (`JS.global`・`addEventListener`・`await`)、`canvas` 要素がある。
  足りないのは、canvas にまとめて描く・ドラッグとページ全体のキー・Worker の VM を呼ぶ口・PC のフォルダ・長い一覧

## スコープ

### 環境の部品 (PicoRuby の gem・Funicular の拡張)

| 部品 | 中身 |
|---|---|
| CRuby に寄せた gem の組み合わせ | Struct・Set・strftime・Digest・正規表現 (mruby-regexp への切り替え)・FileUtils と StringScanner 相当 |
| Prism の構文木の API | CRuby の prism gem と同じ名前と形。prism の定義 (config.yml) から生成する。CRuby の側の prism gem は同じ版 (2.1.0) に揃える |
| Worker の VM | 中身の VM を Worker で動かし、画面の VM から呼んで答えを `await` する口 (`Funicular::Worker` の形) |
| PC のフォルダ | File System Access API でフォルダを選び、中身を Worker のファイルシステムに写して `File`・`Dir` で読み書きさせ、変わった所を書き戻す (`Funicular::LocalFolder` の形) |
| canvas | Ruby の側で描く命令を溜め、JS へ 1 回で渡す (`Funicular::Canvas` の形) |
| ポインタとキー | ドラッグの追跡 (`setPointerCapture`)、ページ全体のキー |
| 長い一覧 | 見えている行だけ描く |

### エディタの側

- 中身 (lib/) を両方の VM で動く書き方に寄せる。ファイルの境目、`Open3` で起こしていた処理を同じ VM の中で呼べる形
  (焼く処理・エンジンでの確かめ) に直す
- 画面を Funicular で書き直す。手元でも同じ画面を配り、CRuby は「ランタイム・端末で試す」とファイルの口だけを受け持つ
  小さな手伝い役にする
- 「エンジンでの確かめ」(台詞が窓に収まるか、など) はブラウザでは別の Worker の VM で動かす
- 「ブラウザで試す」は、同じ公開先の Family mruby のブラウザ版へ書き込んで起動する

### 入れないもの

- ruby.wasm
- Safari・Firefox (File System Access API が無い)。Chromium のデスクトップ版だけ
- ブラウザ版のエディタからランタイム (docker)・端末で試すこと (手元版だけ)
- 上流への PR

## 段

| 段 | 中身 | 終わりの形 |
|---|---|---|
| W0 | 下見: 中身の試験を手元の mruby で流して落ちる所の一覧を作る。picoruby.wasm で地図 1 枚を canvas に描く速さを、1 マスずつ JS を呼ぶ形とまとめて渡す形で比べる | 一覧と数。W1〜W4 の見積もりを直す |
| W1 | gem の組み合わせ (ビルドの設定・正規表現の切り替え・差し替え) を fmruby-core の `rake setup` に載せ、手元の mruby とブラウザ用の picoruby.wasm を同じ組み合わせで作れるようにする。中身の Prism 以外の部分が mruby で通る | Prism を使わない試験が mruby で通る |
| W2 | Prism の構文木の API の gem。CRuby の prism gem を 2.1.0 に揃える | `rake rpg_editor` の中身の試験が CRuby と mruby の両方で全部通る |
| W3 | Worker の VM・PC のフォルダ。中身を Worker で動かし、今の JS の画面の `api()` から呼ぶ | ブラウザだけで RPG エディタが動く (画面は今の JS のまま) |
| W4 | Funicular の拡張 (canvas・ポインタとキー・長い一覧) と、画面の Funicular への書き直し。手元版も同じ画面にする | 画面が全部 Ruby。手元版とブラウザ版が同じ画面 |
| W5 | 公開: 静的なページとして公開先に置く。ブラウザで試す (同じ公開先のブラウザ版)、エンジンでの確かめの Worker | インターネットから使える |

W3 で一度、今の JS の画面のまま動かすのは、Funicular で書き直すときに中身の問題と画面の問題を混ぜないため。

## 受け入れ条件

- Chromium のデスクトップ版だけで、サーバを持たずに、RPG エディタで次ができる: PC のフォルダのゲームを開く、地図と
  イベントと表を直して保存する、焼く、出す前の確認をする、ブラウザ版の Family mruby で試す
- エディタの中身 (lib/) は 1 つで、`rake rpg_editor` の中身の試験が CRuby と mruby の両方で全部通る
- 手元版とブラウザ版が同じ Funicular の画面を使う
- 環境の部品 (gem・Funicular の拡張) は、エディタに依存しない形で置かれ、ほかのアプリから使える

## 未確定事項

- **焼いた PNG のバイト一致**: ブラウザでも今と同じバイトにするなら zlib を wasm に入れる (CompressionStream は圧縮の
  強さを選べない)。一致を求めるかどうか
- **乱数**: 戦闘バランスの表は CRuby と mruby で乱数の列が違う見込み。「同じ種なら同じ表」は VM ごとでよいか
- **公開先**: studio と同じ origin (family-mruby.github.io) に置くか。同じなら「ブラウザで試す」が直接書き込める
- **エディタのブラウザ版の置き場**: family-mruby-apps の tools/rpg_editor の中か、別か
