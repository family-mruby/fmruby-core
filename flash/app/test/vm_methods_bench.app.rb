# Timed workloads for comparing two firmware builds on a board: the method
# cache (MRB_METHOD_CACHE_SIZE) and the VM version show up in the ones that
# call many small methods, the plain loop does not depend on either.
# Each workload runs ROUNDS times; the log has one line per round
# ("vm_methods_bench: <name> round <n> <ms> ms") and the best of each at the end.
# Runs one workload per on_update on the app's main loop (no Task).
# Also times JSON.parse of a ~10 KB JSON text with Japanese strings, built
# in the app (the text is the same on every build).

class Lister
  def initialize(size)
    @size = size
  end

  # bm_so_lists from mruby's benchmark/, smaller
  def run
    li1 = (1..@size).to_a
    li2 = li1.dup
    li3 = []
    while !li2.empty?
      li3.push(li2.shift)
    end
    until li3.empty?
      li2.push(li3.pop)
    end
    li1.reverse!
    return 0 if li1[0] != @size
    return 0 if li1 != li2
    li1.length
  end
end

# A byte reader shaped like a JSON scanner: many small methods per byte.
class ByteReader
  def initialize(text)
    @s = text
    @pos = 0
    @len = text.bytesize
  end

  def eof?
    @pos >= @len
  end

  def peek
    @s.getbyte(@pos)
  end

  def advance
    @pos += 1
  end

  def space?(b)
    b == 32 || b == 10 || b == 9 || b == 13
  end

  def digit?(b)
    b >= 48 && b <= 57
  end

  def skip_space
    advance while !eof? && space?(peek)
  end

  def count
    digits = 0
    quotes = 0
    others = 0
    until eof?
      skip_space
      break if eof?
      b = peek
      if digit?(b)
        digits += 1
      elsif b == 34
        quotes += 1
      else
        others += 1
      end
      advance
    end
    digits + quotes + others
  end
end

class VmMethodsBenchApp < FmrbApp
  ROUNDS = 3

  WORKLOADS = %w[loop fib so_lists hash bytes json_parse]

  def on_create
    clear_user_area
    @gfx.draw_text(8, 8, "vm_methods_bench running", theme_fg)
    @gfx.present
    @best = {}
    @json = make_json
    @step = 0
    Log.info("vm_methods_bench: start (json #{@json.bytesize} B)")
  end

  # One workload per call, so the app stays responsive between them.
  def on_update
    total = ROUNDS * WORKLOADS.length
    if @step < total
      run_one(WORKLOADS[@step % WORKLOADS.length], @step / WORKLOADS.length)
      @step += 1
      if @step == total
        line = WORKLOADS.map { |k| "#{k}=#{@best[k]}" }.join(" ")
        Log.info("vm_methods_bench: best #{line}")
        Log.info("vm_methods_bench: done")
        @gfx.draw_text(8, 20, "done", theme_fg)
        @gfx.present
      end
      return 50
    end
    1000
  end

  def run_one(name, round)
    # an old JSON parser can take a minute on 10 KB: time it once only then
    if name == "json_parse" && round > 0 && @best["json_parse"] && @best["json_parse"] > 5000
      return
    end
    case name
    when "loop" then time(name, round) { plain_loop(200_000) }
    when "fib" then time(name, round) { fib(20) }
    when "so_lists" then time(name, round) { lister_run }
    when "hash" then time(name, round) { hash_access(20_000) }
    when "bytes" then time(name, round) { ByteReader.new(@json).count }
    when "json_parse" then time(name, round) { json_parse(@json) }
    end
  end

  private

  def time(name, round)
    t0 = Machine.board_millis
    yield
    ms = Machine.board_millis - t0
    Log.info("vm_methods_bench: #{name} round #{round} #{ms} ms")
    b = @best[name]
    @best[name] = ms if b.nil? || ms < b
  end

  def plain_loop(n)
    i = 0
    acc = 0
    while i < n
      acc += i
      i += 1
    end
    acc
  end

  def fib(n)
    n < 2 ? n : fib(n - 1) + fib(n - 2)
  end

  def lister_run
    l = Lister.new(1000)
    n = 0
    while n < 20
      l.run
      n += 1
    end
  end

  def hash_access(n)
    h = {}
    i = 0
    while i < 100
      h["key#{i}"] = i
      i += 1
    end
    keys = h.keys
    sum = 0
    i = 0
    while i < n
      sum += h[keys[i % 100]]
      i += 1
    end
    sum
  end

  def json_parse(text)
    v = JSON.parse(text)
    Log.info("vm_methods_bench: json items #{v["apps"].length}") if v.is_a?(Hash)
  rescue => e
    Log.info("vm_methods_bench: json error #{e.class}: #{e.message}")
  end

  # About 10 KB: 48 entries with Japanese names and descriptions.
  def make_json
    parts = []
    i = 0
    while i < 48
      parts << "{\"id\":\"app_#{i}\",\"name\":\"アプリ #{i} 番\"," \
               "\"description\":\"日本語の説明の文です。ゲームと道具の見本 #{i}。\"," \
               "\"version\":\"1.#{i}.0\",\"size\":#{i * 1234},\"tags\":[\"game\",\"tool\",\"見本\"]," \
               "\"ok\":true,\"rating\":#{i}.5}"
      i += 1
    end
    "{\"apps\":[" + parts.join(",") + "],\"count\":48}"
  end
end
