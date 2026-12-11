# config/ を機種ごとの dir にまとめる

> 状態: 完了 | 更新: 2026-12-12 | C1 済 (report/c1.md): 機種ごとの物は config/boards/<機種>/ へ。区画の表は sdkconfig.defaults が名前で指すので config/ 直下に残した

## 目的

config/ には機種ごとの system_conf・sdkconfig.defaults・partitions・storage_exclude と、共通の build.env・services・
exclude_common・証明書・associations、ネイティブ版の machines/ が平らに並んでいる。機種を足すときに 4〜5 個のファイルを
名前の規則で散らして置くことになり、どの機種に何があるかが一目で分からない。

## 方針 (2026-12-12 ユーザ決定: 機種ごとの dir)

- `config/boards/<機種>/` に、その機種の system_conf.toml・sdkconfig.defaults・partitions.csv・storage_exclude.txt を置く
  (機種の名前は今の小文字の名前: naryav3・naryav4・tab5・corep4x・atoms3r・sticks3・atom_display、linux・linux_p4・native・
  native_release・wasm のような ESP32 でない構成も同じ並びにするかは、参照の数を見て決めて report に書く)。
- P4 共通の partitions_p4_common.csv のように複数の機種が使う物は、共通の場所 (config/ 直下か config/common/) に残す。
- 共通の物 (build.env・services*.toml・associations.toml・image_exclude_common・storage_exclude_common・cacrt_*・wifi.toml.example) と
  machines/ は今のまま。wifi.toml (git の外) の置き場は変えない。
- 参照 (Rakefile・rakelib・tools・CMakeLists・wasm・hosted・native・regress の道具・文書) を全部直す。古い名前の写しは残さない。

## 区画の表 (2026-12-12 ユーザ決定: boards/ へ移す)

- `config/boards/<機種>/partitions.csv` (naryav3・atoms3r・atom_display)。P4 の 3 機種で共有する表は `config/boards/partitions_p4_common.csv`。
- sdkconfig.defaults の `CONFIG_PARTITION_TABLE_(CUSTOM_)FILENAME` の 2 行ずつ (5 機種) だけをこのパスに直した。区画の中身は変えない。
