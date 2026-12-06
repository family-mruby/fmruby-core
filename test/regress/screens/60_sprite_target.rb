# frozen_string_literal: true
#
# Drawing into a sprite image is per canvas (doc/area512_compat A4a): one app
# draws into its sprite image all the time while another draws on its own
# canvas, and neither's drawing may land in the other's. sprite_target_a
# shows its image (green, a few dark green pixels) inside a red frame;
# sprite_target_b fills its canvas with yellow and cyan in turn. When the
# display kept one image target for every canvas, b's fills went into a's
# image between a's set_target and reset_target: yellow or cyan showed inside
# the red frame within a second or two (report/a3.md chapter 6).
#
# The Windows are placed by their .app.toml (a at x 4, b at x 150), so the
# red frame is looked for inside a's Window only (x 4..103, y 20..109): a
# desktop icon elsewhere may be red.

Regress::Screens.helpers do
  def st_red?(p) = p[0] > 200 && p[1] < 20 && p[2] < 20
  def st_foreign?(p) = (p[0] > 160 && p[1] > 160 && p[2] < 80) || (p[0] < 80 && p[1] > 160 && p[2] > 140)

  # The red frame's box in img ([x0, y0, x1, y1]) or nil.
  def st_frame(img)
    x0 = y0 = 10_000
    x1 = y1 = -1
    (20...110).each do |y|
      (4...104).each do |x|
        next unless st_red?(img.pixel(x, y))
        x0 = x if x < x0
        x1 = x if x > x1
        y0 = y if y < y0
        y1 = y if y > y1
      end
    end
    x1 - x0 >= 20 && y1 - y0 >= 20 ? [x0, y0, x1, y1] : nil
  end

  # Pixels of b's colours inside the frame.
  def st_leaks(img, box)
    x0, y0, x1, y1 = box
    n = 0
    ((y0 + 1)...y1).each do |y|
      ((x0 + 1)...x1).each { |x| n += 1 if st_foreign?(img.pixel(x, y)) }
    end
    n
  end
end

Regress::Screens.scene "sprite_target", on: %w[modern retro native modern-mruby retro-mruby] do |s|
  a = s.launch "/app/test/sprite_target_a.app.rb"
  s.wait_running(a, "sprite_target_a")
  box = nil
  s.wait_until("sprite_target_a's red frame", timeout: 15) { |img| box = s.st_frame(img) }
  b = s.launch "/app/test/sprite_target_b.app.rb"
  s.wait_running(b, "sprite_target_b")
  s.park
  s.wait_until("sprite_target_b's colours on its canvas", timeout: 15) do |img|
    (150...[img.w, 250].min).any? { |x| s.st_foreign?(img.pixel(x, 60)) }
  end
  # Both draw every 50 ms; watch for a while.
  clock = -> { Process.clock_gettime(Process::CLOCK_MONOTONIC) }
  deadline = clock.call + 8
  frames = 0
  while clock.call < deadline
    img = s.capture
    frames += 1
    leaks = s.st_leaks(img, box)
    if leaks > 0
      raise Regress::Screens::Failure,
            "#{leaks} px of sprite_target_b's colours inside sprite_target_a's sprite image #{box.inspect} (capture #{frames})"
    end
    sleep 0.1
  end
  s.confirm("no drawing of b in a's sprite image over #{frames} captures")
  s.close_app(b, "sprite_target_b")
  s.close_app(a, "sprite_target_a")
end
