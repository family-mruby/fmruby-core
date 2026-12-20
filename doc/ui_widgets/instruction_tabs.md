# タブの部品の指示書: FmrbUI#tabs を足し、ストアのタブを置き換える

## 前提

- ユーザ (2026-12-21): 「タブの部品だけ作ってみたい」。FmrbUI に無いので、ストア (rack_server N13) はタブを自前で描いている
  (main/ruby/default_app/appstore/appstore_draw.rb の draw_tabs と当たり判定)
- N13 のタブの見た目がそのまま基準: 枠線だけで塗らない (ボタンと見分ける)、選んでいるタブは背が高く上辺に強調色の帯、下の線が開いて
  中身とつながる、字が濃い。ほかは低く字が薄い。行の右端に小さな部品 (↻ や Pictures) を並べられる余地
- ランチャーと設定のダイアログのタブは Spinel のデスクトップ (main/ruby/kernel/system_desktop) で、FmrbUI (mruby) の外。この段では触らない。
  エディタのファイルのタブ (editor/tabs.rb) も種類が違う (閉じる・並べ替え) ので対象外

## やること

1. lib/gems/picoruby-fmrb-app/mrblib/fmrb-ui.rb に `tabs` の部品を足す。形は既存の部品 (button・toggle・scrollbar) に合わせる:
   `@ui.tabs(:id, x, y, w, h, ["Find", "Installed", "Lists"], selected: 0)`、選ばれた時のイベント (既存の部品のイベントの返し方に合わせる)、
   `set_value`/`value` で選択、`move`、`set_visible`、`set_label` (要るなら)。キー操作 (フォーカスがあるとき左右で移る、を既存の決まりに
   合わせて)。下の線の開き方と、行の残りに引く下の線を部品が持つ。タブの幅は字に合わせる (最小幅あり)
2. ストアの自前のタブをこの部品に置き換える。見た目は N13 と同じ (描画の記録の差は座標・順序の違いだけになるのが望ましい。見た目が変わる
   所があれば前後の写しを report に)
3. sig/fmrb_ui.rbs、test/fmrb_ui/run.rb (描画と当たり判定とイベントの試験)、アプリを書く人向けの説明 (FmrbUI の部品の一覧がある文書。
   doc/reference か skill の fmrb-app-new の該当の所) に足す
4. VM プール: ストアの前後を同じ場面で測る (整理で KB 単位で増やさない決まり。部品を使わないアプリには増えないこと)

## 確認

- `rake regress` (ストアの記録が変わるなら差を見て、座標・順序だけなら基準を別コミットで更新)、`ruby test/fmrb_ui/run.rb`、`rake regress:screens`
- sim (Retro と Modern) でストアのタブをクリックとキーで切り替え、写しを前後で

## 止まる条件

- ストアの見た目・動きが変わる選び方が要る、FmrbUI の既存の部品の動きを変える必要が出た、範囲外の変更。report に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` はしない。実機は使わない
- コメントは ASCII、PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
- 見つけた不具合は直し、別のコミットにして report に書く
- report: report/tabs.md
