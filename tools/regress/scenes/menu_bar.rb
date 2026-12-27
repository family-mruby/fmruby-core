# frozen_string_literal: true
#
# The desktop's menu bar while an app has the camera (doc/camera): the shipped
# bar, taskbar and remote shell mark, without the rest of the desktop. The
# answer of FmrbSystem.camera_in_use? is the scene's.

module MenuBarScene
  module_function

  def define
    dir = File.join(Regress::CORE, "main/ruby/kernel/system_desktop")
    %w[taskbar rshell_mark].each { |f| load File.join(dir, "#{f}.rb") }
    klass = Class.new(FmrbApp) do
      include TaskbarMixin
      include RshellMarkMixin
    end
    # As in system_desktop.app.rb, with the power button there
    { MENU_BAR_HEIGHT: 13, MENU_BG: FmrbConst::THEME_MENU_BG, POWER_ITEMS: [:reset], POWER_CELL_W: 10,
      POWER_PAD: 14, CLOCK_RIGHT: 104, POWER_CELL_RIGHT: 16, SOUND_CELL_W: 10, STATUS_RIGHT: 118,
      WIFI_ICON_W: 10 }.each { |name, v| klass.const_set(name, v) }
    Object.const_set(:SystemDesktopApp, klass)
    load File.join(dir, "menu_bar.rb")
    klass.class_eval do
      def on_create
        @window_width = Regress::Env.target.screen[0]
        @wifi_probe = 0
        @kana_mode = 0
        @rshell_on = false
        @camera_on = false
        @taskbar_apps = Array.new(40) { |i| { pid: i, name: "a", vm_type: 0, ch: "A" } }
        draw_menu_bar
        @gfx.present
      end

      # The second's tick, as far as the mark goes
      def on_update
        if camera_state_changed
          draw_menu_bar
          @gfx.present
        end
        1000
      end
    end
  end
end

Regress.app "menu_bar", nil do
  on { |t| t.family != "mini" }
  window fullscreen: true, any_size: true, name: "desktop"
  klass "SystemDesktopApp"
  inline { MenuBarScene.define }

  scene "camera_mark" do |s|
    s.start
    s.run(2000)
    s.mark("an app opens the camera")
    s.env.extra[:camera_in_use] = true
    s.run(2000)
    s.mark("it has closed it")
    s.env.extra[:camera_in_use] = false
    s.run(2000)
  end
end
