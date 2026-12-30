#---fmrb
# app_screen_name = "every12"
#---
# every12.app.rb - for test.mjs, beside every17.app.rb: two programs that sleep
# for different times.
count = 0
loop do
  count += 1
  File.open("/home/every12.txt", "a") { |f| f.write("#{count} #{Time.now.to_i}\n") }
  sleep 12
end
