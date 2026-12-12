# frozen_string_literal: true

# The records the Spinel base reads from main/app/fmrb_spx_app.c (doc/app_base_unify B5).
#
# These functions are not on the app boundary (sig marks their methods
# %a{fmrb.internal}; mruby builds the Hash in C): the Spinel FFI shim
# (FmrbSpxApp, main/ruby/spinel/fmrb_app_ffi.rb) packs a record into a :binstr
# and the Spinel base reads it at fixed offsets. The shape is written here
# once; tools/boundary/gen.rb writes from it
#
#   the packed C struct the shim fills  components/fmrb_common/include/fmrb_gen/fmrb_spx_records.h
#   the Spinel method that reads it     main/ruby/spinel/fmrb_gen/fmrb_boundary_wrap.rb
#
# so the offsets are no longer written twice. The records of the boundary
# itself (sig's record aliases) have their Spinel readers by the same rule
# (gen.rb, "Spinel wrappers").
#
# A field is [name, type] or [name, type, width]:
#   :u8 :u16 :u32 :i16 :i32  little-endian integers
#   :bool                    one byte, true when not 0
#   :name, width             a NUL-padded string of width bytes (SpxBytes.read_name)
#   :pad, width              bytes nobody reads (name nil)
# and may end with conv: "method" (the value goes through it: a code to a String).
#
# A reader:
#   method   the Ruby method ("Class.name(args)" for a singleton)
#   call     the FFI call that returns the :binstr
#   pre      lines before the call (an argument made a String)
#   list     true: the :binstr is N records one after another (an Array of Hashes)
#   nil      true: nil when the :binstr is shorter than one record (the shim
#            answers "" for none)
#   ctype    the C struct's name
SPX_RECORDS = [
  { method: 'FmrbApp.ps', call: 'FmrbSpxApp.fmrb_spx_app_ps', list: true,
    ctype: 'fmrb_spx_app_ps_t',
    fields: [[:id, :u8], [:state, :u8], [:type, :u8], [:vm_type, :u8],
             [:gen, :u32], [:stack_water, :u32], [:mem_total, :u32], [:mem_used, :u32],
             [:mem_free, :u32], [:mem_frag, :i32], [:name, :name, 32], [:headless, :bool],
             [nil, :pad, 3]] },
  { method: 'FmrbApp.heap_info', call: 'FmrbSpxApp.fmrb_spx_app_heap_info',
    ctype: 'fmrb_spx_app_heap_info_t',
    fields: [[:free, :u32], [:total, :u32], [:min_free, :u32], [:largest_block, :u32],
             [:iram_free, :u32], [:iram_total, :u32]] },
  { method: 'FmrbApp.last_error', call: 'FmrbSpxApp.fmrb_spx_app_last_error', nil: true,
    ctype: 'fmrb_spx_app_last_error_t',
    fields: [[:name, :name, 64], [:error, :name, 112]] },
  { method: 'FmrbApp.wifi_info', call: 'FmrbSpxApp.fmrb_spx_app_wifi_info', nil: true,
    ctype: 'fmrb_spx_app_wifi_info_t',
    fields: [[:connected, :bool], [:ip, :name, 16], [:ssid, :name, 33], [:hostname, :name, 32]] },
  { method: 'FmrbApp._clear_cache(path)', pre: ['s = path.to_s'],
    call: 'FmrbSpxApp.fmrb_spx_app_clear_cache(s, s.bytesize)',
    ctype: 'fmrb_spx_app_clear_cache_t',
    fields: [[:ok, :bool], [:deleted, :u32], [:status, :i32]] },
  { method: 'FmrbApp.usb_devices', call: 'FmrbSpxApp.fmrb_spx_app_usb_devices', list: true,
    ctype: 'fmrb_spx_app_usb_device_t',
    fields: [[:type, :u8, { conv: '_usb_type_str' }], [:layout_valid, :bool], [:vid, :u16], [:pid, :u16],
             [:addr, :u8], [:slot, :u8], [:report_len, :u16]] },
  # The clock it set, in UTC: the same fields as FmrbApp.wallclock, each a u16.
  { method: 'FmrbSystem.set_wallclock(year, month, day, hour, minute, second)', nil: true,
    call: 'FmrbSpxApp.fmrb_spx_app_set_wallclock(year, month, day, hour, minute, second)',
    ctype: 'fmrb_spx_app_set_wallclock_t',
    fields: [[:year, :u16], [:month, :u16], [:day, :u16], [:hour, :u16], [:minute, :u16],
             [:second, :u16]] }
].freeze
