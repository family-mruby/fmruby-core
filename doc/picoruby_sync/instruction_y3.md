# Y3 の指示: 内蔵 RAM の増えを戻し、周辺の残りを片付ける

> 状態: 完了 | 更新: 2026-12-08 | report/y3.md。 `$!` で .data に落ちたシンボルのリスト (約 7 KB) を const に戻す、CMake の src/machine.c、内蔵 RAM を develop と同じ条件で比べる

計画は plan.md、直前の段は report/y2c.md (5 章が `$!` の調べ、Y4 に回したもの)。Y1 の見立てでは Y3 は
Spinel・picoruby-ti・HAL の合わせだったが、Y2 の中でほぼ済んだ。Y3 は Y2c で見つかった残りを扱う。

## やること

1. **`$!` のシンボルのリストを const に戻す (y2c.md 5 章の (a)+(b))**。新しい mruby-compiler は rescue と ensure のたびに
   `$!` を読み書きし、`$!` に C で書ける presym の名前が無いので、それを含む irep のシンボルのリストが const にならず
   .data (内蔵 RAM) に置かれる (NARYAv3 で 7032 B、使う箇所 123)。
   - presym.rb・scanning.h・cdump.c に `$!` の名前を足す (a)。cdump.c に識別子の gvar の枝を足す (b)。
     上書きは lib/upstream の patch (whole-file copy) で、setup.rake のコメントに理由と「上流が取り込んだら外す」を書く。
   - 利用者から見た動きは変わらないこと (生成されるコードの中身は同じで、置き場所だけが変わる) を確かめる。
   - 決まり: Family mruby は内蔵 RAM を増やさない (2026-11 からのユーザの決まり)。ユーザの了承済み。
2. **CMake の src/machine.c**: picoruby-machine の `src/machine.c` を CMake が libmruby とは別にコンパイルしている。
   今は object に `debug_printf` しか入らずリンクで引かれないが、リンクの順で二重定義になりうる (y2c.md)。
   CMake が組む理由を調べ、要らなければ外す・要るなら二重にならない形にする。ソースをビルドから外すのは、
   libmruby の側で同じものが組まれている (重複をやめるだけ) ときに限る。
3. **内蔵 RAM を develop と同じ条件で比べる**: NARYAv3 と TAB5 について、develop の版と feature/picoruby-sync の版を
   それぞれビルドし、`idf.py size-components` で DIRAM・IRAM・flash を比べる (develop の版は git worktree で作る。
   置き場は wt/ の下。終わったら worktree と build を消す)。1 の前後で、増えが戻ったことを数字で示す。
   残った増えがあれば、どの部品 (libmruby.a ほか) かまで書く。**減らす直しは入れず、表にして返す**
   (減らし方はユーザと決める)。
4. `rake regress` を流す。

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream、rakelib、components/picoruby-esp32 (CMakeLists.txt)、
  doc/picoruby_sync。
- develop の版をビルドするための worktree (wt/ の下、終わったら消す)。
- fmruby-graphics-audio・上流の写し・実機は触らない。sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y3.md`: 1 と 2 の中身、3 の表 (develop と branch、1 の前と後)、見立てと違った点、残件。
- コミットは feature/picoruby-sync に、まとまりごとに。規約は fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- 1 の直しで生成されるコードが変わる (置き場所以外が変わる) と分かったとき。
- 内蔵 RAM の残りの増えが、直しの選び方を要するほど大きいとき (表にして返す)。
- sdkconfig・graphics-audio・実機・sudo が要るとき。
