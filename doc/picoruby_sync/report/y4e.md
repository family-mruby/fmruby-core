# Y4e の報告: require と Shell の Sandbox もコンパイルの後に文脈を返す (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | picoruby-sandbox がコンパイルの文脈 (Prism 2 の構文木の arena と定数の表) を Sandbox の GC まで持っていたのを、コンパイルの直後に返すようにした (lib/upstream の上書き 1 つ)。持ち続ける理由は残っていなかった。sim (Modern) の Services の VM プールは GC の前で 646,400 → 563,376 (-83,024)、GC の後は同じ (540 KB)。Shell の irb の表示 (エラーを含む) は前と同じ画素。regress の host 44/44、regress:run は y4c と同じ数、checkpoint WEB=0 は ok

指示は ../instruction_y4e.md。元の見立ては y4b.md の 6 章の 1 と 7 章の 2、同じ種類の直しは y4c.md。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| 文脈を持っていた理由 (1 章) | もう無い。前はシンボルの intern を Sandbox#execute まで遅らせていて、そのとき定数の表が要った。上流の 760917ba が intern をコンパイルの時に移したが、文脈を返す所は「次の compile」と「Sandbox の GC」のまま残った |
| 直し方 (2 章) | `sandbox_compile_sub` の最後 (intern と options の受け渡しの後) と、`Sandbox.new` の `mrc_create_task` の後で文脈を返す。lib/upstream/patch/picoruby-sandbox/src/mruby/sandbox.c (whole-file copy、"fmrb: fix" 2 か所) |
| picoruby-require | 文脈を別に持っていない。`require` は 1 回ごとに `Sandbox.new('require')` → `load_file(inline: true)` → `close` で、文脈は Sandbox の直しで返る |
| VM プール (3 章) | Services (GC の前) 646,400 → 563,376 (-83,024)。PicoRuby demo (require 1 つ) 648,672 → 631,808 (-16,864)。Shell の irb は変わらない (5 行の後 585,880 → 585,960) |
| 動き (4 章) | Shell の irb の画面は、時計を除いて画素まで同じ (正常・NoMethodError・RuntimeError・コンパイルの失敗) |
| 確認 (5 章) | `rake regress` host 44/44 (描画の記録は 22 件が直す前から落ちる、5 章)、`regress:run` は y4c の後と同じ数、`regress:checkpoint WEB=0` ok |

## 1. 文脈を持っていた理由

picoruby-sandbox (src/mruby/sandbox.c) の `SandboxState` は `mrc_ccontext *cc` を持ち、返すのは次の 2 か所だけだった。

- `sandbox_compile_sub` の頭 (次の compile の前) と、コンパイルが失敗したとき。
- `mrb_sandbox_state_free` (Sandbox のオブジェクトが GC で掃除されたとき)。`close` は task を閉じるだけで文脈は返さない。

コンパイルの後に文脈を読む所を全部見た。

| 読みうるもの | 今の作り | 文脈が要るか |
|---|---|---|
| シンボル (irep の syms・lv・debug info のファイル名) | `sandbox_compile_sub` の中で `mrc_resolve_intern` 済み (VM のシンボルになり、名前は写される。y4c 1.2) | 要らない |
| irb の局所変数を次の行に渡す options | compile の直後に `ss->options` へ戻し、`cc->options = NULL`。`Sandbox#result` は irep の lv (VM のシンボル) から作り直す | 要らない |
| `remove_lv` | compile の中で済む | 要らない |
| コンパイルのエラー (diagnostics) | 誰も読まない。失敗の時は前から文脈をその場で返していた。Shell は「Error: Compilation failed」、require は「<path>: compile failed」を自分で出す | 要らない |
| execute・run_inline・result・error | irep と task だけを読む | 要らない |

経緯: 上流の 05c41885 ("Fix memory leak (a bit)") が文脈を GC のときに返すようにした頃は、`mrc_resolve_intern` を
`Sandbox#execute` で呼んでいて、compile から execute までは定数の表 (= 文脈) が要った。760917ba (#452) が、
script の文字列が先に GC される不具合のために intern をコンパイルの時に移したが、文脈を返す時期は変えなかった。
今は理由が残っておらず、返し忘れに当たる。

Prism 1 の頃は木をコンパイルの中で返していたので、残るのは定数の表くらいだった。Prism 2 は木の arena も文脈が
返るまで持つので、require 1 回ごとにそのファイルの構文木の分が、Sandbox が GC されるまで VM プールに残った。

`Sandbox.new` も task のための小さな台本 (`Task.current.suspend`) をコンパイルして、その文脈を次の compile まで
持っていた。`.mrb` を読む Sandbox (`load_mrb`・`exec_mrb`) は compile しないので、この文脈を GC まで持っていた。

## 2. 直し方

lib/upstream/patch/picoruby-sandbox/src/mruby/sandbox.c (上流と同じ版のファイルの写しに 2 か所):

1. `mrb_sandbox_initialize`: `mrc_create_task` (中で intern する) の直後に `free_ccontext(ss)`。
2. `sandbox_compile_sub`: `ss->options` を受け取った後、成功・失敗に関わらず `free_ccontext(ss)`。失敗のときの
   `free_ccontext` はここにまとまる。

頭の `free_ccontext` と `mrb_sandbox_state_free` の `free_ccontext` は残した (どちらも NULL なら何もしない)。
mruby/c の版 (src/mrubyc/sandbox.c) は Family mruby では使わないので触っていない。

rakelib/setup.rake の「(sandbox.c patch dropped: ...)」の行を、写しの行と理由・「上流が直したら外す」の注釈に置き換えた。

シンボルの GC (y4c の検収の注意) について: intern から proc が irep を持つまでの順は変えていない
(compile の後は `sandbox_hold_irep` が proc を作る。上流の 576b2f09)。文脈を返すのはその間の確保を増やさない。

上流に出せる形: そのまま出せる (`sandbox_compile_sub` と `mrb_sandbox_initialize` に 1 行ずつ)。RAM の小さい
rp2040 の R2P2 でも、irb の 1 行・require 1 回ごとに構文木の分が次の compile か GC まで残るのが減る。
doc/reference/picoruby_upstream_pr_candidates.md に足すかは親の判断。

## 3. VM プール (sim、Modern)

測り方: Modern (TAB5) の sim を前と後で作り (`FMRB_HW_TARGET=TAB5 rake build:linux`)、同じ手順を踏んで、debug server の
`ps` で使用量 (B) を読み、続けて `gc` をかけてもう一度読んだ。Services は Modern にだけある (Retro の sim では動かない)。
y4b の値は実機 (P4-Nano) のもので、ここは sim で前後を測った。

| アプリ | 場面 | 前 (GC の前) | 後 (GC の前) | 差 | 前 (GC の後) | 後 (GC の後) |
|---|---|---:|---:|---:|---:|---:|
| Services | 起動の後 (サービス 3 つを require、1 分の間 3 回同じ値) | 646,400 | 563,376 | **-83,024** | 540,520 | 540,272 |
| FM-Shell | irb で 5 行 (4 章) | 585,880 | 585,960 | +80 | 579,000 | 579,072 |
| PicoRuby demo | 起動の 5 秒後 (require 1 つ) | 648,672 | 631,808 | -16,864 | 568,920 | 568,784 |

- Services は、GC の後とほぼ同じ所まで下がった (GC の前と後の差が 106 KB → 23 KB)。残りの 23 KB は文脈ではない
  ほかのごみ。y4b で実機の P4-Nano が +109 KB (GC の後は +22 KB) だった分の大半がこれに当たる。
- Shell の irb は 1 つの Sandbox を使い回し、前も次の compile で前の行の文脈を返していた。残っていたのは最後の 1 行の
  文脈だけで、irb の 1 行は小さいので差は出ない。
- GC の後の数は前と後で同じ (違いは 300 B 以内)。直しは回収されるまでの間だけに効く。
- PicoRuby demo の「VM pool after compile」は前後とも used=575,768 / peak=912,744 (アプリの本体の道は y4c で直し済み)。

`rake regress:run` (sim、Retro と Modern を作り直して流す。数は控えの前に GC をかけた後の使用量) は、y4c の
「直した後」の列と同じか数百 B の違い。GC の後に測る道具なので、この直しは表に出ない (前の数は y4c.md 3 章)。

| 場面 | アプリ | y4c の後 | 今回 |
|---|---|---:|---:|
| idle (Modern) | Services | 540,480 | 540,272 |
| idle (Modern) | system_desktop | 883,208 | 883,216 |
| running (Modern) | Kamon | 508,432 | 508,432 |
| running (Modern) | MML | 502,104 | 502,104 |
| running (Modern) | StackChan Remote | 489,144 | 489,144 |
| running (Modern) | Spinel Hello | 480,672 | 480,672 |
| running_tools (Modern) | FlappyDemo | 527,104 | 527,104 |
| running_transfer (Modern) | Transfer | 814,392 | 814,352 |
| running (Retro) | Kamon | 510,248 | 510,248 |
| running_transfer (Retro) | Transfer | 814,352 | 814,312 |

要約は前と同じく FAILED (基準は develop の値のままで、y4a の (a) の分が多い)。基準は更新していない。

## 4. 利用者から見た動き

sim (Modern) で Shell を開き、`irb` に入って次の 5 行を打った画面を、前と後で比べた。

```
a = 1 + 2       => 3
undefined_x     => #<NoMethodError: undefined method 'undefined_x' for Class>
raise "boom"    => #<RuntimeError: boom>
1 +* 2          Error: Compilation failed
```

`tools/fmrb_pngdiff.rb` で、メニューバーの下 (0,12,426,228) は 0 画素の違い。全体の違い 48 画素はメニューバーの時計だけ。
require の道は Services のサービス 3 つと PicoRuby demo の 2 つ目のファイルで動いた (ログの「started」と画面)。
require のコンパイルの失敗は `load_file` が自分で RuntimeError にするので、文字は変わらない。

## 5. 確認

| 道具 | 結果 |
|---|---|
| `rake regress` | host 44/44。描画の記録は 290 通過・22 落ち。落ちたのは全部 nsf_player の mini の 2 つの大きさ (128x128・240x135) の「a baseline with no scene」(場面の無い基準が残っている)。描画の記録はホストの Ruby で走り、この直し (C の Sandbox) を通らない。c5ef01bf (mini の像から窓を開くアプリを外した) で場面が mini から外れ、基準が残ったものと見ている (直す前の木では流していない)。基準は触っていない |
| `rake regress:run` | 3 章。FAILED は基準 (develop) との比べで、y4c と同じ項目 |
| `rake regress:checkpoint WEB=0` | ok (標準・全部 mruby とも全場面、5.0 分。「requires」「shell」の場面も通った。move no answer は 1,519 ms・1,518 ms) |

## 6. 残件

- 上流への提案 (2 章の末尾) を候補の台帳に足すか。
- nsf_player の mini の基準 22 件 (5 章)。この段の外。
- 基準 (run) は更新していない (y4c と同じく、develop から branch に移すのはユーザに表を見せてから)。

## 7. 後片付け

- sim は落とした (compose down)。native は起動していない。build-linux/ は Modern (TAB5) の後のビルドのまま
  (regress:run の後に作り直されている)。graphics-audio・実機・上流の写しには触れていない。

## 親の検収 (2026-12-08)

- コミット 2 つ。範囲の外の変更なし、個人の値なし。
- rake regress の 22 件の失敗は Y4e と関係なく、親の c5ef01bf (Headless の像から窓のアプリを外した) の結果だった:
  nsf_player・smf_player・picorabbit の mini の 2 つの大きさの場面が作られなくなり、基準だけが残っていた。ユーザの決定の
  そのままの結果なので `rake regress:update` で消した (8df03c36)。その後 rake regress は host 44/44、描画の記録 290/290。
- 上流に出せる直しとして doc/reference/picoruby_upstream_pr_candidates.md に足した。
