-- Holds more than one page of its pool (doc/vm_mem_pages P3), the Lua
-- counterpart of page_grow.app.rb: every step keeps a 32 KB string and 64
-- small ones and throws as much away, until it holds TARGET_KB. On a build
-- with paged app pools (Modern, the simulation) the pool grows by a page each
-- time Lua's emergency collection cannot make room, and the log shows it:
--   MEMPOOL: Pool 5 grew by page 7 (holds 8,7, ...)
-- Killing the app gives every page back:
--   MEMPOOL: Pool 5 gave back pages 8,7,...
-- Where pools do not grow (Retro), it ends with "not enough memory".

local TARGET_KB = 4096
local BIG = 32 * 1024

local kept, small = {}, {}
local held, step = 0, 0

-- Every kept string still holds what was written into it.
local function check()
  local bad = 0
  for i = 1, #kept do
    local want = 97 + (i % 26)
    local s = kept[i]
    if #s ~= BIG or s:byte(1) ~= want or s:byte(BIG) ~= want then bad = bad + 1 end
  end
  Log.info("page_grow_lua: holding " .. (held // 1024) .. " KB, check " ..
           (bad == 0 and "ok" or (bad .. " bad")))
end

function on_create()
  Log.info("page_grow_lua: start, target " .. TARGET_KB .. " KB")
end

function on_update()
  if held < TARGET_KB * 1024 then
    step = step + 1
    kept[#kept + 1] = string.rep(string.char(97 + (step % 26)), BIG)
    local junk = string.rep("z", BIG) .. step
    for i = 1, 64 do small[#small + 1] = "s" .. step .. "-" .. i end
    held = held + BIG
    if step % 16 == 0 or held >= TARGET_KB * 1024 then
      Log.info("page_grow_lua: held " .. (held // 1024) .. " KB (" .. #kept .. " big, " ..
               #small .. " small)")
    end
    if held >= TARGET_KB * 1024 then check() end
  end
  gfx:fill_rect(0, 0, 220, 40, 0xFF)
  gfx:draw_text(8, 8, "held " .. (held // 1024) .. " KB", 0x00)
  gfx:present()
  return 50
end
