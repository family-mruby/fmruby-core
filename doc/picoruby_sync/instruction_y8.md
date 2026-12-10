# Y8 の指示: 上流のファイルの丸ごとの写しを、きれいになる所だけ差分にする

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (feature/corep4x から切った作業ブランチ y8/patchify) | 2026-12-10

## 目的

lib/upstream にある上流のファイルの丸ごとの写し (setup_copy と、ディレクトリごと写すもの) は、上流の直しを
黙って捨てる。差分 (setup_patch、y7 で足した。`git apply`、当たらなければ止まる) にすれば、上流が変わったときに
気づける (plan.md「追従で得た知見」、report/y7.md 9 章)。**差分にしたほうがきれいになるものだけ**を移す。

## やること

1. 棚卸し: rakelib/setup.rake が lib/upstream から上流の木へ写すものを全部挙げ、それぞれ上流の今の
   ファイル (submodule の pin の版) と比べて、変えた行数・変えた理由 (印 "fmrb:" など) を表にする。
   ファイルを足すだけのもの (上流に無いファイル)、build_config・gembox のような自前のファイルは対象外と書く。
2. 判断の目安 (表に判定を書く): 上流のファイルに対する変更が小さく局所的なものは差分へ。大半を書き換えた
   もの・丸ごと置き換え (picoruby-machine) はそのまま。迷うものは理由を添えてそのまま。
3. 差分へ移すものは、`git diff` で作った .patch を lib/upstream/patch/<まとまり>/ に置き、setup_copy を
   setup_patch に替え、写しのファイルを消す。1 つの上流の木に複数の差分が当たるなら、当てる順を決める。
4. 確かめ: `rake clean` してから `rake setup` が差分を当てて止まらないこと、当てた後の上流の木が移す前と
   **バイト単位で同じ**こと (移す前の木を控えて diff -r)。その後 `rake build:linux` と `rake regress`。
   最後に 1 回 `FMRB_HW_TARGET=TAB5 rake build:esp32` (S3 は `NARYAv3`) が通ること。
   木が同じなら動きは変わらないので、sim の画面・size・実機は流さない。

## 止まる条件

- 上流の木が移す前と同じにならないもの (その 1 件は写しのまま残し、report に書く)。
- setup の仕組み (setup_patch の当て方・順・止まり方) を変える必要が出たとき。小さな足しなら書いてよいが、
  動きが変わるなら止まって返す。
- submodule の pin を動かす必要が出たとき (動かさない)。

## 範囲

- 触ってよい: lib/upstream/、rakelib/setup.rake、doc/picoruby_sync/ (report/y8.md と plan.md の残件の行)。
- 触らない: submodule の中を直接 (setup が当てる以外で)、sdkconfig、ほかの機能のコード。
- コミットは作業ブランチへ (英文、`refactor(upstream): ...`、Co-Authored-By)。push しない。
- 終わったら build/ は消さなくてよい (本体 checkout) が、`build/` を ESP32 のどの機種で終えたかを report に書く。

## report/y8.md に書くこと

棚卸しの表 (移した/残した、理由)、差分の数と行数、木の比較の結果、流した道具とその要約の行、残件。
