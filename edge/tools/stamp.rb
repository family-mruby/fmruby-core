# stamp.rb - after linking core (edge/CMakeLists.txt): put the identity of the
# build into core.wasm, and check what a saved image relies on.
#
#   ruby edge/tools/stamp.rb <core.wasm> <core.js>
#
# The identity is the SHA-256 of both files, in a custom section "fmrb_build".
# An image is only resumed by the build that saved it (edge/host/machine.mjs).
#
# A saved image holds the linear memory and the stack pointer. The other
# mutable globals of the module are known to need no saving; one more than
# those stops the build, because it may be state that would be lost
# (doc/cloudflare/report/e2.md).

require "digest"

SECTION = "fmrb_build"
# In order: __stack_pointer, tempRet0, __stack_end, __stack_base, and
# Asyncify's state and data pointer.
KNOWN_MUTABLE_GLOBALS = 6
I32 = 0x7f

wasm_file, js_file = ARGV
abort "usage: stamp.rb <core.wasm> <core.js>" unless js_file
wasm = File.binread(wasm_file)
abort "stamp.rb: #{wasm_file} is not wasm" unless wasm.start_with?("\0asm\x01\0\0\0".b)

def leb(value)
  out = "".b
  loop do
    byte = value & 0x7f
    value >>= 7
    return out << byte if value.zero?
    out << (byte | 0x80)
  end
end

def read_leb(bytes, at)
  value = shift = 0
  loop do
    byte = bytes.getbyte(at)
    at += 1
    value |= (byte & 0x7f) << shift
    shift += 7
    return [value, at] if byte < 0x80
  end
end

sections = []
at = 8
while at < wasm.bytesize
  start = at
  id = wasm.getbyte(at)
  size, body = read_leb(wasm, at + 1)
  at = body + size
  sections << [id, wasm.byteslice(body, size), wasm.byteslice(start, at - start)]
end

globals = sections.find { |id,| id == 6 } or abort "stamp.rb: no global section"
body = globals[1]
count, at = read_leb(body, 0)
mutable = 0
count.times do
  type = body.getbyte(at)
  mutable += 1 if body.getbyte(at + 1) == 1
  at += 2
  # Emscripten's are all i32.const (0x41) and end (0x0b).
  abort "stamp.rb: a global of an unexpected kind" unless type == I32 && body.getbyte(at) == 0x41
  _, at = read_leb(body, at + 1)
  abort "stamp.rb: a global with an unexpected initial value" unless body.getbyte(at) == 0x0b
  at += 1
end
if mutable != KNOWN_MUTABLE_GLOBALS
  abort "stamp.rb: #{mutable} mutable globals instead of #{KNOWN_MUTABLE_GLOBALS}; " \
        "see whether a saved image has to carry the new one"
end

plain = wasm.byteslice(0, 8) + sections.reject { |id, content,|
  next false unless id.zero?
  length, name_at = read_leb(content, 0)
  content.byteslice(name_at, length) == SECTION
}.map(&:last).join
id = Digest::SHA256.hexdigest(plain + File.binread(js_file))
content = leb(SECTION.bytesize) + SECTION.b + id
File.binwrite(wasm_file, plain + "\0".b + leb(content.bytesize) + content)
puts "stamp.rb: build #{id[0, 16]}"
