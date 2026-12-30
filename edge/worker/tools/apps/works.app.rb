#---fmrb
# app_screen_name = "works"
#---
# works.app.rb - for test.mjs: a program with three seconds of work between two
# sleeps.
@count = 0
def note(text)
  File.open("/home/works.txt", "a") { |f| f.write("#{text} #{@count} #{Time.now.to_i}\n") }
end

loop do
  @count += 1
  note "begin"
  30.times { sleep 0.1 }
  note "end"
  sleep 13
end
