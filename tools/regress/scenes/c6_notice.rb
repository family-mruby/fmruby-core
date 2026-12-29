# frozen_string_literal: true
#
# What the desktop says about the ESP32-C6 whose version does not fit
# (main/ruby/kernel/system_desktop/c6_notice.rb, doc/wifi_latency): the notice,
# the Network dialog and About, one scene per state and language. The shipped
# files run in an app of the scene's own; the state is the scene's
# (env.extra[:c6]: state, version, line).

module C6NoticeScene
  # name => [c6_state, c6_version, c6_line]
  STATES = {
    "old" => [2, "1.4.1", 2], "new" => [3, "2.12.1", 1], "suspect" => [5, "", 1],
    "no_link" => [6, "", 1], "ok" => [1, "2.12.1", 2], "silent" => [4, "", 1], "none" => [-1, "", 0]
  }.freeze

  module_function

  def define
    dir = File.join(Regress::CORE, "main/ruby/kernel/system_desktop")
    %w[i18n error_dialog network_dialog about_dialog].each { |f| load File.join(dir, "#{f}.rb") }
    klass = Class.new(FmrbApp) do
      include ErrorDialogMixin
      include NetworkDialogMixin
      include AboutDialogMixin
    end
    { MENU_BAR_HEIGHT: 13, ON_WEB: false }.each { |name, v| klass.const_set(name, v) }
    Object.const_set(:SystemDesktopApp, klass)
    load File.join(dir, "c6_notice.rb")
    klass.class_eval do
      def draw_foreground
        clear_user_area
        draw_network_dialog
        draw_about_dialog
        @ui.flush
        draw_error_dialog
        @gfx.present
      end

      def draw_panel_frame(x, y, w, h, title_h, bg, title_bg)
        @gfx.fill_rect(x, y, w, h, bg)
        @gfx.fill_rect(x, y, w, title_h, title_bg)
      end

      def desktop_overlay_open? = @error_dlg_open || @net_open || @about_open
      def notify_overlay_state(*) = nil
      def notify_overlay_after_dialog = nil
      def update_composite_regions = nil
      def close_launcher = nil
      def close_dropdown = nil

      def on_create
        DesktopStrings.register
        @ui = FmrbUI.new(self)
        build_network_widgets
        draw_foreground
      end

      # The second's tick, as far as the notice goes
      def on_update
        tick_c6_notice
        1000
      end
    end
  end
end

Regress.app "c6_notice", nil do
  on { |t| t.family == "modern" }
  window fullscreen: true, any_size: true, name: "desktop"
  klass "SystemDesktopApp"
  inline { C6NoticeScene.define }

  C6NoticeScene::STATES.each do |name, c6|
    %w[en ja].each do |lang|
      scene "#{name}_#{lang}", lang: lang do |s|
        s.env.extra[:c6] = c6
        s.start
        told = [2, 3, 5, 6].include?(c6[0])
        s.env.extra[:c6_notice] = c6[0] if told
        s.run(2000)
        s.app.close_error_dialog
        s.mark("a second later, and not again")
        s.run(2000)
        s.mark("Network")
        s.app.open_network_dialog
        s.app.close_network_dialog
        s.mark("About")
        s.app.open_about_dialog
        s.app.close_about_dialog
        s.mark("a radio asked for: refused #{s.app.c6_refuses?}, Config#{s.app.c6_config_note}")
      end
    end
  end
end
