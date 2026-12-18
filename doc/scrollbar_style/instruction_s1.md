# S1 の指示書: スクロールバーを C の形にする

> 計画: plan.md

## やること

1. lib/gems/picoruby-fmrb-app/mrblib/fmrb-ui.rb の `Scrollbar` の描き方を C の形にする:
   - バーの左の線 (x) だけを残す。△▽の箱 (draw_rect) と、溝との区切りの線は描かない
   - △▽は `fill_triangle` で、横の中心はバーの内側 (左の線を除いた幅) の中心。押している間は、そのボタンの範囲 (左の線を除く) を C_HIGHLIGHT で塗って見せる
   - つまみは `fill_round_rect` (半径 3、ただし幅・高さの半分を超えない)、色は C_BORDER、枠線なし。左右とも 1 ドット空ける (幅 10 なら x+2 から幅 7)
   - 溝は今どおり背景で塗る
2. 右下の角: その Window が大きさを変えられ (`resize_corner` > 0)、バーの下端が利用領域の下端、右端が利用領域の右端に届くときは、バーの高さを `resize_corner` だけ詰めて描き、押す判定もその範囲に限る。詰めた所は描かない (Window の枠が描く印をつぶさない)。ログビューアのように、アプリがすでに角を空けている場合は二重に詰めない
3. Scrollbar を使わずにスクロールバーを描いている所を全部探し、同じ形に揃える。少なくとも main/ruby/kernel/system_desktop/launcher.rb の update_scrollbar_thumb (つまみだけを直接描く高速の道) と、
   Spinel の基底 (main/ruby/spinel/fmrb_app_base_spinel.rb の SCROLLBAR_* と draw_scrollbar 系、あれば)。デスクトップは Spinel でも動くので、両方で同じ見た目になること。
   AREA512 の互換 (lib/gems/picoruby-fmrb-area512) は元の見た目に合わせる物なので触らない。エディタが自前で描いていれば報告に書く (揃えるかは親が決める)
4. 確認: `rake regress`。描画の記録の基準が変わるので、変わった場面を挙げ、写しを見てから別のコミットで更新する。写しは、ネイティブ版 (Modern) でシェル (大きさを変えられる Window、長い出力で
   バーが出る)、ログビューア、ランチャー (アプリが多くてバーが出る状態)、ファイルマネージャを、sim の Retro (テーマが違う) でシェルとランチャーを撮り、
   作業用の一時の場所に PNG で置く (リポジトリには入れない)。右下の角は拡大した写しも

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない、lib/ を直したら `rake clean`)。実機は使わない。push しない

## 止まる条件

- 形を変えると、つまみが小さすぎて見えなくなる・押せなくなるなど、動きが変わる所が出たとき
- アプリの書き換えが要るとき (本数と名前)
- 内蔵 RAM が増えるとき、VM の量が KB 単位で増えるとき
- 2 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/scrollbar_style/report/s1.md。plan.md には触らない
- コミット: `feat(ui): ...` など英語。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。文書・コミットに PC 固有の情報を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 重い回帰 (`regress:run`・`:size`・`:screens`) は流さない (親がリリースの前にまとめて流す)
- 親は試験を流し直さないので、流したものと結果を正確に書く
