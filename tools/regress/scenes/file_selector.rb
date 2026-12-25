# frozen_string_literal: true
#
# The file dialog an app asks for (doc/file_selector), and the File Manager's
# panel beside it (the same path row, order and shortened names).
#
# The mouse desktop's: the shipped mixins and the two files that reopen its
# class for the panels and the questions (panels.rb, kernel_messages.rb),
# without the rest of the desktop. The keys desktop's: the shipped program
# itself, on its 320x170 screen.

module FileSelectorScene
  LONG = "a_very_long_name_for_a_picture_that_does_not_fit_in_the_row_at_all_nor_in_a_wider_one_either.sprite.png"
  DEEP = "/home/projects/a_folder_with_a_long_name/another_folder_with_a_long_name/and_one_more_level/last"

  module_function

  def files(s)
    s.seed("/home/zeta/inner.txt", "x")
    s.seed("/home/art/hero.png", "p" * 1500)
    s.seed("/home/art/tiles.BMP", "b" * 20)
    s.seed("/home/art/notes.txt", "n" * 5)
    s.seed("/home/art/icons/a.png", "a")
    s.seed("/home/art/\u7d75\u3092\u63cf\u304f\u7df4\u7fd2\u7528\u306e\u3068\u3066\u3082\u9577\u3044" \
           "\u540d\u524d\u306e\u30d5\u30a1\u30a4\u30eb\u305d\u306e\u4e8c\u3064\u76ee\u306e\u63a7\u3048.png", "j")
    s.seed("/home/art/#{LONG}", "l" * 70_000)
    s.seed("#{DEEP}/x.rb", "x")
    s.seed("/home/apple.rb", "puts 1\n")
    s.seed("/home/Berry.rb", "puts 2\n")
    30.times { |i| s.seed(format("/home/many/f%02d.txt", i), "t" * i) }
  end

  def ask(s, mode, more = {})
    s.control({ "cmd" => "file_select", "requester_pid" => 5, "mode" => mode, "dir" => "", "app" => "Editor" }.merge(more))
  end

  def define
    dir = File.join(Regress::CORE, "main/ruby/kernel/system_desktop")
    %w[i18n desktop_common confirm_dialog file_manager file_copy file_selector].each { |f| load File.join(dir, "#{f}.rb") }
    klass = Class.new(FmrbApp) do
      include DesktopCommonMixin
      include FileSelectorMixin
      include FileManagerMixin
      include FileCopyMixin
      include ConfirmDialogMixin
    end
    klass.const_set(:MENU_BAR_HEIGHT, 13)
    Object.const_set(:SystemDesktopApp, klass)
    %w[panels kernel_messages].each { |f| load File.join(dir, "#{f}.rb") }
    klass.class_eval do
      def on_create
        # The desktop is the whole screen, less the lines a Retro one cannot show
        t = Regress::Env.target
        @window_width = t.screen[0]
        @window_height = t.screen[1] - (t.family == "retro" ? t.margin[1] : 0)
        @ui = FmrbUI.new(self, bg_painter: self)
        build_confirm_widgets
        build_file_selector_widgets
        build_file_manager_widgets
        @fsel_ask_path = ""
        draw_foreground
      end

      def close_launcher = nil
      def close_dropdown = nil
      def launcher_delete_confirmed = nil
      def launcher_delete_cancelled = nil

      def draw_foreground
        draw_file_selector if @file_selector_open
        draw_file_manager if @file_manager_open
        draw_confirm_dialog if @cdlg_open
        @gfx.present unless @ui.flush
      end

      # The dispatch of system_desktop.app.rb, as far as these panels go.
      def on_event(ev)
        case ev[:type]
        when :mouse_down, :mouse_up
          id = @ui.handle(ev)
          if id
            handle_confirm_dialog_widget(id) if @cdlg_open
            handle_file_selector_widget(id) if @file_selector_open
            return
          end
          @ui.flush
          return if ev[:type] == :mouse_down
          if @cdlg_open
            close_confirm_dialog unless hit_confirm_dialog?(ev[:x], ev[:y])
          elsif @file_selector_open
            return handle_file_selector_click(ev[:x], ev[:y]) if hit_file_selector?(ev[:x], ev[:y])
            close_file_selector(nil)
          end
        when :key_down
          return handle_confirm_dialog_key(ev[:scancode]) if @cdlg_open
          return unless @file_selector_open
          return if handle_file_selector_key(ev[:scancode], ev[:character] || 0)
          return unless @file_selector_mode == "save"
          id = @ui.handle(ev)
          id ? handle_file_selector_widget(id) : draw_foreground
        end
      end
    end
  end
end

Regress.app "file_selector", nil do
  on { |t| t.family != "mini" }
  window fullscreen: true, any_size: true, name: "desktop"
  klass "SystemDesktopApp"
  inline { FileSelectorScene.define }
  prelude { FmrbSystem.define_singleton_method(:linux_apps) { |*| "" } }
  setup { |s| FileSelectorScene.files(s) }

  %w[en ja].each do |lang|
    scene "open_#{lang}", lang: lang do |s|
      s.start
      FileSelectorScene.ask(s, "open")
      s.tap(:fsel_ok)                    # nothing selected: nothing happens
      s.key :down                        # [art]
      s.tap(:fsel_ok)                    # a folder: into it
      s.key :end
      s.tap(:fsel_ok)                    # a file: the answer
      s.mark("again: the folder of the last choice")
      FileSelectorScene.ask(s, "open")
      s.key :esc
      s.mark("another app: /home")
      FileSelectorScene.ask(s, "open", "app" => "NSF Player")
      s.key :esc
    end

    scene "save_#{lang}", lang: lang do |s|
      s.start
      FileSelectorScene.ask(s, "save", "dir" => "/home/art", "name" => "hero.png")
      s.key :enter
      s.key :esc                         # No: the name stays
      s.tap(:fsel_ok)
      s.click(2, 100)                    # beside the question: No
      s.tap(:fsel_ok)
      s.tap(:cdlg_no)
      s.key :backspace                   # the field still has the keyboard
      s.key "g"
      s.key :enter
      s.tap(:cdlg_yes)
      s.mark("a folder's name")
      FileSelectorScene.ask(s, "save", "name" => "icons")
      s.key :enter
      s.key "2"
      s.key :enter
    end
  end

  scene "places" do |s|
    s.seed("/mnt/sd/card.txt", "c")
    s.start
    FileSelectorScene.ask(s, "open", "dir" => "/home/art")
    s.tap(:fsel_sd)
    s.tap(:fsel_home)
    s.tap(:fsel_up)
    s.tap(:fsel_app)
    s.mark("by the keys")
    s.key :tab
    s.key :right
    s.key :enter                         # Home
    s.key "b"                            # Berry.rb
    s.key "a"                            # apple.rb, then round to art
    s.key "a"
  end

  scene "empty_folder" do |s|
    s.start
    FileSelectorScene.ask(s, "open", "dir" => "/home/zeta", "types" => "png")
    %i[down up pgdn end home enter right].each { |k| s.key k }
    s.key "a"
    s.click(100, 100)
    s.tap(:fsel_ok)
    s.key :left                          # up, by the keys
    s.key :backspace
    s.mark("in / Up does nothing")
    s.tap(:fsel_up)
    s.key :left
    s.key :esc
    s.mark("save")
    FileSelectorScene.ask(s, "save", "dir" => "/home/zeta", "types" => "png")
    %i[down up end enter].each { |k| s.key k }
    s.tap(:fsel_ok)
    s.key :left
  end

  scene "types" do |s|
    s.start
    FileSelectorScene.ask(s, "open", "dir" => "/home/art", "types" => "png,bmp")
    s.tap(:fsel_types)
    4.times { s.key :tab }
    s.key :enter
  end

  scene "save_types" do |s|
    s.start
    # no extension: the first kind's, and hero.png is there already
    FileSelectorScene.ask(s, "save", "dir" => "/home/art", "types" => "png,bmp", "name" => "hero")
    s.key :enter
    s.key :esc
    s.key :esc
    s.mark("a new name")
    FileSelectorScene.ask(s, "save", "dir" => "/home/art", "types" => "png,bmp", "name" => "new.txt")
    s.key :enter
  end

  scene "new_folder_ja", lang: "ja" do |s|
    s.start
    FileSelectorScene.ask(s, "save", "dir" => "/home/zeta", "name" => "a.txt")
    s.tap(:fsel_mkdir)
    s.key "x"
    s.key :esc                           # given up: the file's name is back
    s.tap(:fsel_mkdir)
    s.key "n"
    s.key :enter                         # made, and into it
    s.key :enter
    s.mark("it is there")
    FileSelectorScene.ask(s, "save", "dir" => "/home/zeta")
    s.tap(:fsel_mkdir)
    s.key "n"
    s.tap(:fsel_ok)
  end

  scene "long_path" do |s|
    s.start
    FileSelectorScene.ask(s, "open", "dir" => FileSelectorScene::DEEP)
    s.key :left
    s.key :esc
    FileSelectorScene.ask(s, "open", "dir" => "/home/many")
    s.key :end
    s.key :enter
  end

  scene "file_manager" do |s|
    s.start
    s.app.open_file_manager
    s.app.fmgr_navigate_dir("home")
    s.app.fmgr_navigate_dir("art")
    s.app.fmgr_navigate_dir("..")
    s.app.fmgr_navigate_dir("many")
    s.mark("the last row's menu, inside the panel")
    s.app.fmgr_move_to(30)
    s.app.fmgr_open_context_for_selection
    s.app.close_file_manager
  end

  # The confirm dialog breaks a long question into lines and grows with them.
  %w[en ja].each do |lang|
    scene "confirm_lines_#{lang}", lang: lang do |s|
      s.start
      name = "a_rather_long_file_name_that_goes_on_and_on_for_two_lines_or_more.app.rb"
      ["Berry.rb", name, name + name + name].each do |n|
        s.mark("#{n.length} letters")
        s.app.fmgr_ask_delete(s.app.fmgr_delete_question(n))
        s.key :esc
      end
      s.mark("words, and lines of its own")
      s.app.open_confirm_dialog("Remove Weather?\n3 installed apps use it:\nWeather Board, Morning Page, Rain Alarm for the Garden", "x")
      s.key :esc
      s.mark("more than the screen takes")
      s.app.open_confirm_dialog((1..60).map { |i| "line #{i}" }.join("\n"), "x")
      s.key :esc
    end
  end
end

Regress.app "keys_file_selector", "main/ruby/kernel/system_desktop_keys.app.rb" do
  on { |t| t.screen == [426, 240] }
  window fullscreen: false, w: 320, h: 170, name: "desktop"
  prelude do
    Object.const_set(:FmrbKernel, Module.new { def self.boot_complete! = nil })
    FmrbSystem.define_singleton_method(:power_actions) { [:exit] }
  end
  setup do |s|
    FileSelectorScene.files(s)
  end

  scene "open_ja", lang: "ja" do |s|
    s.start
    FileSelectorScene.ask(s, "open", "dir" => "/home/art")
    s.key :end
    s.key :enter
  end

  scene "save" do |s|
    s.start
    FileSelectorScene.ask(s, "save", "dir" => "/home/art", "name" => "hero.png")
    s.key :tab
    s.key :esc                           # back to the list
    s.key :enter
    s.key :down                          # swallowed by the question
    s.key :esc
    s.key :enter
    s.key :enter
  end
end
