# Checks NativeLib and the gem quirc where they run (doc/native_lib/report).
# The gems quirc and nlib_check (test/native_lib/check) and the pictures of
# tools/native_lib/make_qr_images.rb (in /mnt/sd/native_lib or
# /home/native_lib) have to be there.
# Results go to the log ("nlib_check: ...").
#
#   A  all cases        T  times          H  open quirc and keep it
#   S  20 s in a call that asks whether to end    D  5 s in one that does not
#   C  close what H opened
class NativeLibCheck < FmrbApp
  WORK = "/tmp"           # it has files only, no directories

  def on_create
    say("keys: A T H S D C")
    require "nlib_check"
    require "quirc"
    @dir = Dir.exist?("/mnt/sd/native_lib") ? "/mnt/sd/native_lib" : "/home/native_lib"
  end

  def say(text)
    puts "nlib_check: #{text}"
    clear_user_area
    @lines ||= []
    @lines << text
    @lines.shift if @lines.size > 9
    y = 2
    @lines.each do |l|
      @gfx.draw_text(4, y, l, theme_fg)
      y += 10
    end
    present_window
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_A then run_all
    when FmrbConst::KEY_T then times
    when FmrbConst::KEY_H
      @held = ::NativeLib.open(::Quirc::NATIVE)
      say("held")
    when FmrbConst::KEY_C
      @held.close if @held
      say("closed")
    when FmrbConst::KEY_S then long(:spin, 20_000)
    when FmrbConst::KEY_D then long(:deaf, 5_000)
    end
  end

  def long(name, ms)
    lib = ::NativeLib.open(::NLIB_CHECK_NATIVE)
    lib.call(:leak, 1000)
    say("#{name} #{ms}")
    r = lib.call(name, ms)
    say("#{name} -> #{r}")
  rescue StandardError => e
    say("#{name}: #{e.message}")
  end

  # ------------------------------------------------------------ the cases

  def check(name, got, want)
    @count += 1
    return if got == want
    @bad += 1
    say("FAILED #{name}: #{got.inspect}, not #{want.inspect}")
  end

  # The class and a word of the message
  def check_raise(name, klass, word)
    @count += 1
    begin
      got = yield
    rescue StandardError => e
      return if e.class == klass && e.message.index(word)
      got = "#{e.class}: #{e.message}"
    end
    @bad += 1
    say("FAILED #{name}: #{got.inspect}")
  end

  def run_all
    from = FmrbApp.pool_used
    say("pool: #{from}")
    @count = 0
    @bad = 0
    calls
    files
    pictures
    repeats
    small_pool
    say("#{@count} checks, #{@bad} failed")
  rescue StandardError => e
    say("STOPPED #{e.class}: #{e.message}")
  end

  def calls
    lib = ::NativeLib.open(::NLIB_CHECK_NATIVE)
    check("add", lib.call(:add, 40, 2), 42)
    check("add big", lib.call(:add, 1 << 40, -1), (1 << 40) - 1)
    check("half", lib.call(:half, 5.0), 2.5)
    check("half int", lib.call(:half, 5), 2.5)
    check("twice", lib.call(:twice, "a\0b"), "a\0ba\0b")
    check("twice empty", lib.call(:twice, ""), "")
    check("size", lib.call(:size, "abc"), 3)
    check("size nil", lib.call(:size, nil), -1)
    check("none", lib.call(:none), nil)
    check("nothing", lib.call(:nothing), nil)
    check("deep", lib.call(:deep, 0), 1697280)
    err = ::NativeLib::Error
    check_raise("fail", err, "failed on purpose") { lib.call(:fail) }
    check_raise("stray", err, "not its memory") { lib.call(:stray, "abc") }
    check_raise("no function", ArgumentError, "no function") { lib.call(:nope) }
    check_raise("few", ArgumentError, "wrong number") { lib.call(:add, 1) }
    check_raise("many", ArgumentError, "wrong number") { lib.call(:add, 1, 2, 3) }
    check_raise("not Integer", TypeError, "Integer") { lib.call(:add, 1, "2") }
    check_raise("not Float", TypeError, "Float") { lib.call(:half, nil) }
    check_raise("not String", TypeError, "String") { lib.call(:twice, nil) }
    check_raise("no memory", err, "no memory") { lib.call(:leak, 1 << 30) }
    box = lib.call(:box, 7)
    check("unbox", lib.call(:unbox, box), 7)
    box1 = lib.call(:box1, 8)
    check_raise("kind", ArgumentError, "handle") { lib.call(:unbox, box1) }
    check_raise("not a handle", ArgumentError, "handle") { lib.call(:unbox, 12345) }
    check_raise("handle type", TypeError, "handle") { lib.call(:unbox, "x") }
    other = ::NativeLib.open(::NLIB_CHECK_NATIVE)
    check_raise("other's handle", ArgumentError, "handle") { other.call(:unbox, box) }
    lib.call(:drop, box)
    check_raise("dropped", ArgumentError, "handle") { lib.call(:unbox, box) }
    check_raise("dropped twice", ArgumentError, "handle") { lib.call(:drop, box) }
    two = [lib.call(:box, 1), lib.call(:box, 2)]
    check_raise("one given twice", ArgumentError, "twice") { lib.call(:drop2, two[0], two[0]) }
    check("still there", lib.call(:unbox, two[0]), 1)
    lib.call(:drop2, two[0], two[1])
    check_raise("both dropped", ArgumentError, "handle") { lib.call(:unbox, two[1]) }
    boxes = []
    check_raise("handles", err, "too many") { 40.times { boxes << lib.call(:box, 1) } }
    check("31 more", boxes.size, 31)
    lib.close
    lib.close
    check_raise("closed", err, "closed") { lib.call(:add, 1, 2) }
    check("other lives", other.call(:add, 1, 2), 3)
    other.close
    check_raise("new", NoMethodError, "new") { ::NativeLib.new }
  end

  def files
    le = ::NativeLib::LoadError
    @file = nil
    begin
      ::NativeLib.open("/none")
    rescue le => e
      @file = e.message.split(":")[0].split("/")[-1]
    end
    check("a missing file", @file ? @file[-4, 4] : nil, ".fnl")
    good = File.open("#{::NLIB_CHECK_NATIVE}/#{@file}", "r") { |f| f.read }
    broken("empty", "", "not a .fnl")
    broken("text", "hello " * 30, "not a .fnl")
    broken("version", changed(good, 4), "version")
    broken("cpu", changed(good, 6), "CPU")
    cuts = [47, 48, 100, good.bytesize / 2, good.bytesize - 4, good.bytesize - 1]
    cuts.each { |n| broken("cut at #{n}", good.byteslice(0, n), n < 48 ? "not a .fnl" : "size") }
    broken("longer", good + "\0\0\0\0", "size")
    at = 8
    while at < good.bytesize
      broken("byte #{at}", changed(good, at), "broken")
      at += 97
    end
    write(good)
    ::NativeLib.open(WORK).close
    File.delete("#{WORK}/#{@file}")
    check_raise("long path", le, "too long") { ::NativeLib.open("/" + "a" * 600) }
  end

  def changed(bytes, at)
    b = bytes.dup
    b.setbyte(at, b.getbyte(at) ^ 4)
    b
  end

  def write(bytes)
    File.open("#{WORK}/#{@file}", "w") { |f| f.write(bytes) }
  end

  def broken(name, bytes, word)
    write(bytes)
    check_raise(name, ::NativeLib::LoadError, word) { ::NativeLib.open(WORK) }
  end

  # Sets @w and @h
  def picture(name)
    data = File.open("#{@dir}/#{name}.pgm", "r") { |f| f.read }
    head = data.byteslice(0, 15)
    @w = head.split("\n")[1].split(" ")[0].to_i
    @h = head.split("\n")[1].split(" ")[1].to_i
    data.byteslice(15, @w * @h)
  end

  def texts(name)
    gray = picture(name)
    r = ::Quirc.decode(gray, @w, @h).map { |c| c.text }
    r.sort
  end

  def pictures
    ja = "日本語のQRコード: 家族のRuby"
    check("one_320", texts("one_320"), ["https://example.com/family-mruby"])
    check("ja_320", texts("ja_320"), [ja])
    check("two_320", texts("two_320"), ["first", "second"])
    check("two_640", texts("two_640"), ["first", ja])
    check("none_320", texts("none_320"), [])
    gray = picture("two_320")
    codes = ::Quirc.decode(gray, @w, @h)
    c = codes[0].text == "first" ? codes[0] : codes[1]
    check("version", c.version, 1)
    x = c.corners[0][0] - 17
    y = c.corners[0][1] - 47
    check("corner", x * x + y * y < 20, true)
    check_raise("size", ArgumentError, "needs") { ::Quirc.decode(gray, 320, 241) }
    check_raise("no size", ArgumentError, "1 or more") { ::Quirc.decode("", 0, 0) }
    check_raise("too wide", ::NativeLib::Error, "range") { ::Quirc.decode("a" * 5000, 5000, 1) }
    check("1x1", ::Quirc.decode("a", 1, 1), [])
  end

  def used
    GC.start
    FmrbApp.pool_used
  end

  def repeats
    gray = picture("one_320")
    a = 0
    b = 0
    i = 0
    while i < 30
      lib = ::NativeLib.open(::NLIB_CHECK_NATIVE)
      lib.call(:leak, 5000)
      lib.call(:box, 1)
      lib.close if i.even?
      lib = nil
      ::Quirc.decode(gray, @w, @h)
      a = used if i == 5
      b = used if i == 29
      i += 1
    end
    say("pool after 6 and 30 rounds: #{a} #{b}")
    check("no growth", b - a < 2000, true)
  end

  # The pool filled to its last page, and what is left is less than quirc
  # needs for 640x480
  def small_pool
    gray = picture("one_640")
    fill = []
    begin
      while true
        fill << "x" * 50_000
      end
    rescue NoMemoryError
      fill.pop
      fill.pop
      fill.pop
    end
    say("#{fill.size} strings of 50 KB in the pool")
    check_raise("small pool", ::NativeLib::Error, "no memory") { ::Quirc.decode(gray, @w, @h) }
    fill = nil
    GC.start
    check("and then", ::Quirc.decode(picture("one_320"), 320, 240).size, 1)
  end

  # ------------------------------------------------------------ the times

  def times
    load = []
    decode = {}
    GC.start
    i = 0
    while i < 5
      t = Machine.uptime_us
      lib = ::NativeLib.open(::Quirc::NATIVE)
      load << Machine.uptime_us - t
      lib.close
      i += 1
    end
    say("open: #{load.join(" ")} us")
    ["one_320", "one_640"].each do |name|
      gray = picture(name)
      t = []
      i = 0
      while i < 5
        from = Machine.uptime_us
        n = ::Quirc.decode(gray, @w, @h).size
        t << (Machine.uptime_us - from) / 100
        i += 1
      end
      say("#{name}: #{t.join(" ")} x0.1 ms, #{n} codes")
      gray = nil
      GC.start
    end
  rescue StandardError => e
    say("STOPPED #{e.class}: #{e.message}")
  end
end
