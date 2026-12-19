# 実機 (P4-Nano、NARYAv4) での確かめ: 起動時のメモリと途中で足すページ

> 2026-12-19。develop (P1〜P3 入り、93b38bdd の後) を NARYAv4 向けに組み、app_sync で焼いた (app の区画だけ。
> storage の同期は端末の storage が満杯で途中で止まった)。試験のアプリは SD (/mnt/sd) に置いて起動し、終わってから消した

## 起動時のメモリ

| | 3.6.0 (リリース) | P1〜P3 | 差 |
|---|---|---|---|
| M1 mem_init の PSRAM | 15,715,676 | 11,520,448 | -4,195,228 |
| 10 秒ごとの PSRAM free (落ち着いた後) | 9,819,752 | 5,621,316 | -4,198,436 |
| 10 秒ごとの IRAM free | 197,200 | 195,224〜209,252 | ほぼ同じ |

起動時のアリーナ 9 ページ (今の静的なプール 5 MB より 4 MB 多い) のとおり、4 MB 減った。p2 の見込み (約 5.4 MB) より少し多く残った。
crash の印 (Guru・abort) は 0 件。

## 途中で足すページ

| アプリ | 結果 | ページ |
|---|---|---|
| page_grow (Ruby、4 MB) | `holding 4096 KB, check ok`。kill で全部返った | 5 ページ (うち 1 枚は PSRAM から取った) |
| page_grow_lua (4 MB を目指す) | 2.5 MB を持ったところで `not enough memory`。ページは全部返った | 5 ページ |
| page_grow_py (4 MB を目指す) | 3.0 MB を持ったところで MemoryError。ページは全部返った | 5 ページ |

- Lua と Python が止まったのは上限の 6 ページではなく、「PSRAM を 2 MB 残す」決まり:
  `Pages: PSRAM has 2528 KB free, 1 more pages would leave less than 2048 KB`。
- PSRAM から取ったページは持ち続けるので、試験の後の PSRAM free は 3,524,156 (起動直後から 2 ページ分減ったまま)。
- **P4-Nano では、アプリ 1 本が実際に使えるのは 5 ページほど** (アリーナ 9 + PSRAM から 2、残り 2.5 MB)。Ruby は 4 MB を持てたが、
  Lua・Python は細切れと写しの重なりで 2.5〜3 MB。端末で本物の Sinatra (32 ビットで 2.5〜3.5 MB の見込み) を載せるには際どい。
  32 MB の PSRAM のうち、起動時に何が取っているか (画面・tmpfs 8 MB・エディタの文書ほか) の内訳を見て、どこを譲るかを決める必要がある

## Web アプリ (rack_server の N2 の一部)

report は doc/rack_server/report/n2.md

## 追記: P4-Nano の storage を整理した (2026-12-19、ユーザ「鍵情報以外は整理してよい」)

- 満杯の原因: 区画 5,824 KB に対し、ビルドの storage の木だけで 4 KB のブロック単位で約 4.5 MB + ディレクトリ 124 個 (約 1 MB)。
  ほぼ区画いっぱいで、端末側に足した物 (ストアのアプリ・/home) を置く余地がほとんど無い (flash_layout の計画の話)
- 消したもの: ストアの AREA512 のアプリ 11 本 (/app/usr/area512_*。ストアから入れ直せる)、その遊びの保存 /home/area512、
  RPG の開発で送ったアプリ 4 本 (/app/usr の rd_engine・rpg_demo・star_well・nova_front。`.fmrb_dev_push` の印つき、送り直せる)、
  /cache/app (ビルドの写しで、同期で戻る)、古い像の残り 17 個 (/cache/launcher の png、prune)
- 残したもの: /home の鍵・設定・音楽・保存、/app/usr の lottery と piano、/etc/system_conf.toml
- 結果: 同期 (app_sync と同じ) が最後まで通り、空き 1,204 KB。/app/web の見本も入った
