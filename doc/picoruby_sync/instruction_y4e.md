# Y4e の指示: require と Shell の Sandbox もコンパイルの後に構文木を返す

> 状態: 完了 | 更新: 2026-12-08 | report/y4e.md。 y4b.md 7 章の 2。Services の VM プールが +109 KB (GC で 441 KB に戻る) の元

計画は plan.md、直前の段は report/y4b.md (7 章の 2) と report/y4c.md (アプリの本体で同じ種類を直した)。

## やること

1. picoruby-sandbox (require・Shell が使う) が、コンパイルの文脈 (mrc_ccontext、Prism 2 の構文木の arena を持つ) を、
   Sandbox のオブジェクトが GC で掃除されるまで持っている。y4c と同じく、コンパイルの後 (シンボルを VM に intern した後) に
   文脈を返す形にする。
   - 先に確かめること: Sandbox が文脈を持ち続ける理由 (同じ文脈で次の compile をする、エラーの位置を読む など)。
     理由があれば、構文木の arena だけを先に返せる形にする。
   - picoruby-require が別の道で文脈を持っていないかも見る。
   - 上書きは lib/upstream の patch (whole-file copy) で、setup.rake に理由と「上流が直したら外す」を書く。上流 picoruby に
     出せる形なら report に書く。
   - 利用者から見た動きは変わらないこと (Shell・require・エラーの出方)。
2. 確認:
   - `rake regress`
   - sim で Services (と Shell・require を使うアプリ) の VM プールが、直す前より減ること (y4b.md の値と同じ測り方、sim で)。
     `rake regress:run` の表 (基準は更新しない)。
   - Shell でエラーになるコードを打ったときのエラーの出方が前と同じこと (sim で 1 回)。
   - `rake regress:checkpoint WEB=0`

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream、rakelib/setup.rake、doc/picoruby_sync。
- fmruby-graphics-audio・上流の写し・実機は触らない。

## 書くもの

- `doc/picoruby_sync/report/y4e.md`: 文脈を持っていた理由と直し方、VM プールの前後、確認の結果。
- コミットは feature/picoruby-sync に。push はしない。

## 止まる条件

- 直すと Shell や require の動き (エラーの出方を含む) が変わるとき。
- 内蔵 RAM が増えるとき、graphics-audio・実機・sudo が要るとき。
