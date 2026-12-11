# 小さな残り B (sim を使うもの) の指示 (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify)・ルートの sdl2-display (launcher/curation) | 2026-12-12

ユーザの指示「小さな残りをやってからリリース」。sim・build-linux/ はこのサブが使う。build/・実機は触らない。

1. **sim で Alt が届かない**: sdl2-display が修飾の上位バイトを捨てている (report は doc/app_writing_feel/report/w1.md)。Alt が core の
   `ev_alt?` まで届くように直す (線の形のヘッダは components/fmrb_wire/include の 1 か所、graphics-audio の中継も見る)。
   sdl2-display を変えたら `docker compose build sdl2-display`。sim_input の `key alt+x` などで ev_alt? が真になることを確かめる。
2. **sim で 10 秒ごとの VM プールの記録 (`--- VM Pools ---`) が出ない** (report/l5h.md の残り): 理由を見て、出るように直す
   (実機では出ている。sim だけの条件の違いなら合わせる)。
3. **ストアの残り (report/l5s.md)**:
   - Retro の画面で URL の入力欄に先頭しか見えない: 入力中は末尾 (打っている所) が見えるようにする (FmrbUI の text_field の横の
     送りが既にあればそれを使う。無ければストアの側で欄を広げる・2 行にするなど、土台を変えない形で)。
   - 公式の代わりの URL (appstore_base.txt) を Lists の画面で編集できるようにする (今は消すだけ)。
   - 前の名前の縮小画 (/cache/app/appstore/<id>.png) を、起動時か Reload で消す。

確かめ: `rake regress` (描画の記録が変わったら意図した変化だけ見て基準は別コミット)、sim (Retro) で上の各項目を 1 回ずつ画面かログで。
push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
report は report/s9b.md (常体、短く)。終わったら build-linux を既定 (Retro) で作り直し、sim を止める。
