#---fmrb
# app_screen_name = "ways"
#---
# ways.app.rb - sleeps for test.mjs: an ordinary program without a window that
# sleeps in many places and writes what it knows afterwards to /home/ways.txt.
# Every line of it is what CRuby would write.

def note(text)
  File.open("/home/ways.txt", "a") { |f| f.write(text + "\n") }
end

def nap(sec) = sleep(sec)

# Deep in calls, each with a local variable of its own.
def deep(n, sec)
  mine = n * n
  return nap(sec) && 0 if n == 0
  below = deep(n - 1, sec)
  below + mine
end

SEC = 10
note "start"

total = 0
[3, 5, 7].each do |v|
  total += v
  sleep SEC if v == 5
end
note "block #{total}"

note "deep #{deep(12, SEC)}"

begin
  note "ensure begins"
  sleep SEC
  raise "on purpose"
rescue => e
  note "rescued #{e.message}"
ensure
  note "ensured"
end

value = 1000 + (Kernel.sleep(SEC) >= SEC ? 1 : 2) * 3
note "calculation #{value}"

fiber = Fiber.new do |x|
  sleep SEC
  y = Fiber.yield(x + 1)
  y * 2
end
note "fiber #{fiber.resume(1)} #{fiber.resume(21)}"

# Called by a C function, which has no way to put its caller aside.
sorted = [3, 1, 2].sort_by { |v| sleep(SEC) if v == 1; v }
note "under C #{sorted.join(',')}"

task = Task.new { sleep SEC; :done }
task.join
note "task #{task.value}"

count = 0
loop do
  count += 1
  note "count #{count}"
  break if count == 3
  sleep SEC
end
note "end"
