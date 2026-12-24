# frozen_string_literal: true
#
# The desktop's error dialog (main/ruby/kernel/system_desktop/error_dialog.rb)
# with and without the button that opens the place of the error
# (doc/error_jump). The desktop itself is not read here; the shipped mixin
# runs in an app of the scene's own, with the desktop's half as stand-ins.

module ErrorDialogScene
  PLACE = "/app/usr/demo/lib/part.rb"
  TEXT = "undefined method 'foo' for Integer (NoMethodError)\n" \
         "#{PLACE}:12:in boom\n/app/usr/demo/demo.app.rb:5:in on_create"

  module_function

  def define
    dir = File.join(Regress::CORE, "main/ruby/kernel/system_desktop")
    load File.join(dir, "i18n.rb")
    load File.join(dir, "error_dialog.rb")
    Object.const_set(:ErrorDialogSceneApp, Class.new(FmrbApp) do
      include ErrorDialogMixin

      def draw_foreground
        clear_user_area
        draw_error_dialog
        @gfx.present
      end

      def spawn_app(name, path, line) = Regress::Rec.mark("spawn #{name} #{path} line #{line}")
      def notify_overlay_state(*) = nil
      def notify_overlay_after_dialog = nil
      def update_composite_regions = nil
      def close_file_manager = nil
      def on_create = draw_foreground
    end)
  end
end

Regress.app "error_dialog", nil do
  on { |t| t.family != "mini" }
  window w: 320, h: 240, name: "desktop"
  klass "ErrorDialogSceneApp"
  inline { ErrorDialogScene.define }

  %w[en ja].each do |lang|
    scene "place_#{lang}", lang: lang do |s|
      s.seed(ErrorDialogScene::PLACE, "# a file\n")
      s.start
      s.mark("open")
      s.app.open_error_dialog("demo", ErrorDialogScene::TEXT, ErrorDialogScene::PLACE, 12)
      s.mark("E")
      s.app.edlg_key?(FmrbConst::KEY_E)
      s.mark("reopen, click on the button")
      s.app.open_error_dialog("demo", ErrorDialogScene::TEXT, ErrorDialogScene::PLACE, 12)
      s.app.handle_error_dialog_click(20, s.app.edlg_button_y + 5)
      s.mark("reopen, click beside it")
      s.app.open_error_dialog("demo", ErrorDialogScene::TEXT, ErrorDialogScene::PLACE, 12)
      s.app.handle_error_dialog_click(250, s.app.edlg_button_y + 5)
    end
  end

  # No place, a file that is not there: the dialog as it always was.
  scene "no_place" do |s|
    s.start
    s.app.open_error_dialog("demo", "Failed to launch (error -7)")
    s.app.edlg_key?(FmrbConst::KEY_E)
    s.app.close_error_dialog
    s.app.open_error_dialog("demo", ErrorDialogScene::TEXT, "/app/usr/demo/gone.rb", 12)
  end
end
