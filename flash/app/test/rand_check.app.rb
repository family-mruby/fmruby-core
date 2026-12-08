# Logs what rand, Random, srand, shuffle and sample give on this build, one
# line each ("rand_check: <expr> => <value> (<class>)"), and whether Fiber is
# there. Launch it twice across a reboot to see that the first rand values
# differ (the default Random is seeded from the board's random source).

class RandCheckApp < FmrbApp
  def on_create
    clear_user_area
    @gfx.draw_text(8, 8, "rand_check: see the log", theme_fg)
    @gfx.present
    check("rand") { rand }
    check("rand") { rand }
    check("rand(10)") { rand(10) }
    check("rand(1..6)") { rand(1..6) }
    check("srand(42); [rand(1000), rand(1000)]") { srand(42); [rand(1000), rand(1000)] }
    check("srand(42); [rand(1000), rand(1000)] again") { srand(42); [rand(1000), rand(1000)] }
    check("Random.new(7).rand(100) twice") { [Random.new(7).rand(100), Random.new(7).rand(100)] }
    check("Random.rand") { Random.rand }
    check("[1..8].shuffle") { (1..8).to_a.shuffle }
    check("shuffle(random: Random.new(3))") { (1..8).to_a.shuffle(random: Random.new(3)) }
    check("sample") { (1..8).to_a.sample }
    check("sample(2)") { (1..8).to_a.sample(2) }
    check("RNG.random_int") { RNG.random_int }
    check("Fiber") { Fiber }
    Log.info("rand_check: done")
  end

  def on_update
    1000
  end

  private

  def check(label)
    v = yield
    Log.info("rand_check: #{label} => #{v.inspect} (#{v.class})")
  rescue Exception => e
    Log.info("rand_check: #{label} => error #{e.class}: #{e.message}")
  end
end
