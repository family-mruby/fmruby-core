#---fmrb
# app_screen_name = "spin"
#---
# spin.app.rb - for test.mjs: a program that wakes from its sleep and never
# comes to another one.
File.open("/home/spin.txt", "a") { |f| f.write("start\n") }
sleep 10
File.open("/home/spin.txt", "a") { |f| f.write("spins\n") }
n = 0
loop { n += 1 }
