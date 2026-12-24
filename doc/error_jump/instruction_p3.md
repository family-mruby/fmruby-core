# P3 指示書: エラーの Window が開いている間のキーフォーカス

> 状態: 計画済 | 更新: 2026-12-24 | 決定は plan.md「決定: キーの行き先」。report/p1.md の残件 1・2 を直す

## 直す動き

1. **キーだけのデスクトップ** (`sdl_keys` など、`@keys_mode`): アプリが手前にいるときにエラーの Window が開いたら、キーを
   デスクトップに移す。E・Enter ほかのキーは Window に届き、手前のアプリには入らない。閉じたら元のアプリに戻す。
2. **全画面のエディタから F5 で動かしたアプリが失敗したとき**: エラーの Window が見えて、キーが届く。閉じたら全画面の
   エディタに戻る。E なら、戻ったエディタで問題の行が開く。

## 読む所

- `main/ruby/kernel/fmrb_kernel/input_router.rb` の `overlay_take_keys`・`overlay_give_keys_back` (普通のデスクトップにはもうある。
  `@keys_mode` と `@fullscreen_pid` のときは何もしない)
- `main/ruby/kernel/fmrb_kernel.rb` の `overlay_state`・`app_error`・`tick_process`
- `main/ruby/kernel/fmrb_kernel/app_lifecycle.rb` の `cleanup_terminated_app` (`@pending_unpark`・`held_for`)・`keys_after_exit`
- `main/ruby/kernel/system_desktop_keys.app.rb` の `notify_overlay_state` (今は空)・`on_event`、`system_desktop/error_dialog.rb`

## 気を付けること

- 閉じる前に、元のアプリが終わる・エディタが起動する・別のアプリが手前に来る場合がある。キーがどこにも行かない状態を作らない。
- エラーの Window が見えない場面 (別の全画面のアプリが動いている間に、ほかのアプリがエラーになった) では、キーを奪わない。
- 普通のデスクトップの今の動き (Window のアプリ・File Manager・ランチャー) は変えない。
- 全画面のアプリの停止と再開の順には、既にある注意書き (終わりかけのアプリの始末の間に止めると全体が止まる) がある。守る。

## 受け入れ条件

ネイティブ版で、標準の組・全部 mruby・`sdl_keys` のうち関係するもので確認する。

1. `sdl_keys` で、エディタが手前のときに別のアプリがエラーになる: E で行が開き、エディタに「e」が入らない。
2. 同じ場面で Enter: Window が閉じ、エディタに改行が入らず、その後の打鍵はエディタに入る。
3. 全画面のエディタから F5 で失敗: Window が見える。Enter で全画面のエディタに戻って打鍵が入る。E で行が開く。
4. 全画面のエディタから F5 で動かしたアプリが普通に終わったときは、今までどおりすぐエディタに戻る。
5. 普通のデスクトップで Window のエディタが手前のとき: E と Enter の動きが今までと同じ。
6. `rake regress` が通る。

## 触ってよい範囲

`main/ruby/kernel/` の下と、`doc/error_jump/report/p3.md`。C のコード・sig・ほかのアプリは触らない。

## 止まる条件

- 見立てと食い違う事実、範囲外の変更が要るとき。
- 上の 2 つ以外の場面でキーの行き先や全画面の動きが変わる直し方しか無いとき。
- ユーザの作業が要るとき。

## 作業場所と後片付け

本体の checkout。`build/`・`build-linux/` は触らない。自分が起こしたネイティブ版は落とす。目安は 45 分。

## report に書くこと

条件ごとの結果と判定の根拠、直した所、見立てと違った点、撤回した仮説、残件。
