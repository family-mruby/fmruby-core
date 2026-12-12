# frozen_string_literal: true
#
# step_view (flash/app/test/step_view.app.rb), the step reader of the live
# run: steps from a sensor's topic counted on the screen. It took over from
# walk_scroller, which moved to the store (doc/archive/launcher_curation L6). The
# scenery that walk_scroller drew with draw_tile is kept up by
# draw_tile_test (flash/app/test/draw_tile_test.app.rb) below.

module StepViewScenes
  NODE = "fmruby-d4e5f6"
  KEY = "asterism/#{NODE}/step/pedometer/step"

  module_function

  def step(s, n, iv = 520)
    s.net.put(KEY, { "steps" => n, "interval_ms" => iv, "cadence" => 115, "event" => "step" })
  end
end

Regress.app "step_view", "flash/app/test/step_view.app.rb" do
  scene "start" do |s|
    s.start
    s.update(2)
  end

  scene "steps" do |s|
    s.start
    s.update(2)
    StepViewScenes.step(s, 100)
    s.update
    (101..106).each do |n|
      StepViewScenes.step(s, n)
      s.update
    end
  end
end

Regress.app "draw_tile_test", "flash/app/test/draw_tile_test.app.rb" do
  scene "start" do |s|
    s.start
    s.update
  end
end
