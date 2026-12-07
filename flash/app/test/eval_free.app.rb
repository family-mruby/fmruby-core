# eval frees what it compiled once the proc is gone (doc/eval_irep_leak).
# Each case runs the same step ROUNDS_LO and then ROUNDS_HI times, with a
# GC.start after every step, and compares the app's own mem_used (FmrbApp.ps)
# at the two points. Before the fix every eval kept its irep until the VM
# closed (about 0.9 KB for "1 + 1"). Then the code eval made has to keep
# working after the GC: methods, classes, blocks and procs it defined.
# Results go to the log as "EVALFREE ok|NG ...", then "EVALFREE done".

EVF_ROUNDS_LO = 5
EVF_ROUNDS_HI = 45
# Growth allowed over the 40 extra rounds, in bytes. The GC and the pool's
# free lists move a little; the leak was 35 KB for "1 + 1" alone.
EVF_SLACK = 2048

EVF_FLOOR = <<~RUBY
  proc do
    rooms = []
    5.times do |i|
      rooms << { name: "room" + i.to_s, exits: [i - 1, i + 1], items: [] }
    end
    on_enter = lambda { |who| "welcome " + who }
    talk = proc do |n|
      if n > 2
        "many"
      else
        case n
        when 0 then "none"
        when 1 then "one"
        else "two"
        end
      end
    end
    [rooms.size, on_enter.call("x"), talk.call(1), talk.call(3)]
  end
RUBY

def evf_check(label, got, want)
  Log.info("EVALFREE #{got == want ? 'ok' : 'NG'} #{label}: got #{got.inspect}, want #{want.inspect}")
end

def evf_mem
  used = nil
  (FmrbApp.ps || []).each do |p|
    name = p[:name].to_s
    used = p[:mem_used] if name == "eval free" || name.include?("eval_free")
  end
  used
end

def evf_step(kind)
  case kind
  when :small
    eval("1 + 1")
  when :floor
    eval(EVF_FLOOR).call
  end
  nil
end

def evf_rounds(kind, n)
  n.times do
    evf_step(kind)
    GC.start
  end
  GC.start
  evf_mem
end

def evf_measure(kind)
  lo = evf_rounds(kind, EVF_ROUNDS_LO)
  hi = evf_rounds(kind, EVF_ROUNDS_HI)
  if lo.nil? || hi.nil?
    Log.info("EVALFREE NG #{kind}: no mem_used in FmrbApp.ps")
    return
  end
  # Run the low count again: the first pass also warms the symbol table and
  # the pool's free lists, so compare HI against a LO taken after it.
  lo = evf_rounds(kind, EVF_ROUNDS_LO)
  hi2 = evf_rounds(kind, EVF_ROUNDS_HI)
  grow = hi2 - lo
  per = grow / (EVF_ROUNDS_HI - EVF_ROUNDS_LO)
  Log.info("EVALFREE #{grow <= EVF_SLACK ? 'ok' : 'NG'} mem #{kind}: lo=#{lo} hi=#{hi2} grow=#{grow} per_eval=#{per} (first hi=#{hi})")
end

def evf_survivors
  # Code that eval defined lives on in methods, classes and procs after the
  # proc eval made is gone.
  eval("def evf_defined(x) = x * 2")
  eval(<<~RUBY)
    class EvfMade
      def initialize(n)
        @n = n
      end
      def twice
        [1, 2].map { |i| @n * i }
      end
    end
  RUBY
  kept = eval("proc { |a| a + a + 1 }")
  maker = eval("lambda { |k| proc { k * 10 } }")
  from_maker = maker.call(4)
  eval("EvfMade.send(:define_method, :thrice) { @n * 3 }")
  20.times do
    eval("[1, 2, 3].map { |v| v + 1 }")
    GC.start
  end
  evf_check("def from eval", evf_defined(21), 42)
  evf_check("class from eval", EvfMade.new(3).twice, [3, 6])
  evf_check("define_method from eval", EvfMade.new(3).thrice, 9)
  evf_check("proc from eval", kept.call(5), 11)
  evf_check("closure made by an eval'd lambda", from_maker.call, 40)
  bad = begin
    eval("1 +")
    :no_error
  rescue SyntaxError, ScriptError, StandardError
    :error
  end
  evf_check("syntax error raises", bad, :error)
  evf_check("eval after a syntax error", eval("2 * 3"), 6)
end

class EvalFreeApp < FmrbApp
  def on_create
    GC.start
    evf_survivors
    evf_measure(:small)
    evf_measure(:floor)
    Log.info("EVALFREE done")
    @done = true
  end

  def on_update
    1000
  end
end
