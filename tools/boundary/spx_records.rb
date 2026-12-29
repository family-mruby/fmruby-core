# frozen_string_literal: true

# The records the Spinel base reads from main/app/fmrb_spx_app.c (doc/archive/app_base_unify B5).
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
    fields: [[:name, :name, 64], [:error, :name, 1024], [:path, :name, 128], [:line, :u32]] },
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

# The Spinel base's FmrbSystem methods that only pass their arguments on to the
# FFI shim, or always give one answer on a Spinel desktop (doc/archive/app_base_unify
# B6). gen.rb writes each into fmrb_boundary_wrap.rb; one with Ruby of its own
# (power_actions, power) stays in fmrb_app_base_spinel.rb.
#
#   method   the Ruby method with its parameters ("Class.name(a, b = 1)")
#   const    the answer, without calling C (a machine without it)
#   call     the shim's function (default fmrb_spx_app_<name>); the arguments
#            go in order: an integer as it is, a bool: one as 1/0, a str: one
#            ({param: local}) as local = param.to_s, then local and local.bytesize
#   ret      :value (default, as C answers), :nil (call, then nil),
#            :nonzero (!= 0), :one (== 1)
SPX_PASS = [
  # The Linux PC's applications, opening a file in one, the PC's settings and
  # notices (doc/linux_native L9b, L11, L14): only the native program has them,
  # and its desktop is the mruby one. A Spinel desktop answers as every
  # machine without them does.
  { method: 'FmrbSystem.linux_apps(mode, lang)', const: '""' },
  { method: 'FmrbSystem.linux_launch(id)', const: '-1' },
  { method: 'FmrbSystem.linux_handlers(path)', const: '""' },
  { method: 'FmrbSystem.linux_open(id, path)', const: '""' },
  { method: 'FmrbSystem.bt_devices', const: '""' },
  { method: 'FmrbSystem.notices_gen', const: '-1' },
  { method: 'FmrbSystem.notices', const: '""' },
  { method: 'FmrbSystem.notice_dismiss(id)', const: 'nil' },
  { method: 'FmrbSystem.linux_settings(page)', const: 'false' },
  { method: 'FmrbSystem.set_audio_mute(on)', bool: %i[on], ret: :nil },
  { method: 'FmrbSystem.set_audio_volume(step)', ret: :nil },
  # Apply a volume without saving it (Config's live preview).
  { method: 'FmrbSystem.preview_audio_volume(step)', ret: :nil },
  # The caller wrote the mute and volume into system_conf itself.
  { method: 'FmrbSystem.audio_conf_saved', ret: :nil },
  # The release build's WiFi remote control (Config, doc/remote_guard G2):
  # -1 not here, 0 off, 1 on. The pairing number while "Pair a PC" is open
  # (-1 none, -2 locked), how many PCs hold a token.
  { method: 'FmrbSystem.remote_access' },
  { method: 'FmrbSystem.remote_access_code' },
  { method: 'FmrbSystem.set_remote_access(on)', bool: %i[on], ret: :nil },
  { method: 'FmrbSystem.set_remote_pairing(on)', bool: %i[on], ret: :nil },
  { method: 'FmrbSystem.remote_access_paired' },
  { method: 'FmrbSystem.revoke_remote_access', ret: :nonzero },
  # Remote desktop video going out: 0 = none, 1 = MJPEG, 2 = H.264.
  { method: 'FmrbSystem.rd_stream_state' },
  # Whether an app has the camera (the desktop's mark).
  { method: 'FmrbSystem.camera_in_use?', call: 'fmrb_spx_app_camera_in_use', ret: :one },
  { method: 'FmrbSystem.reboot', ret: :nil },
  # The Wi-Fi page's text (doc/wifi_settings), "" where the network is not
  # chosen here; joining, leaving and forgetting, Bluetooth's power and a
  # device's link: false where this machine cannot (fmrb_platform_sys.h).
  { method: 'FmrbSystem.wifi_networks(scan = false)', bool: %i[scan] },
  { method: 'FmrbSystem.wifi_connect(ssid, password = "")', str: { ssid: 's', password: 'pw' }, ret: :one },
  { method: 'FmrbSystem.wifi_disconnect', ret: :one },
  { method: 'FmrbSystem.wifi_forget(ssid)', str: { ssid: 's' }, ret: :one },
  { method: 'FmrbSystem.wifi_power_save?', call: 'fmrb_spx_app_wifi_power_save', ret: :one },
  { method: 'FmrbSystem.set_wifi_power_save(on)', bool: %i[on], ret: :one },
  { method: 'FmrbSystem.ble_auto_start?', call: 'fmrb_spx_app_ble_auto_start', ret: :one },
  { method: 'FmrbSystem.set_ble_auto_start(on)', bool: %i[on], ret: :one },
  # The ESP32-C6 beside a P4 (doc/wifi_latency). Only a P4 desktop calls them.
  { method: 'FmrbSystem.c6_state' },
  { method: 'FmrbSystem.c6_version' },
  { method: 'FmrbSystem.c6_line' },
  { method: 'FmrbSystem.c6_notice' },
  # The update of its firmware (doc/c6_update).
  { method: 'FmrbSystem.c6_update_file' },
  { method: 'FmrbSystem.c6_update_start(version)', str: { version: 's' }, ret: :one },
  { method: 'FmrbSystem.c6_update_status' },
  { method: 'FmrbSystem.c6_update_done' },
  { method: 'FmrbSystem.bt_power(on)', bool: %i[on], ret: :one },
  { method: 'FmrbSystem.bt_connect(addr, on)', str: { addr: 's' }, bool: %i[on], ret: :one },
  # BLE host UI state (0 = off); the BLE settings window (doc/ruby_asterism
  # report/cf2.md): open it for seconds (0 closes), seconds left.
  { method: 'FmrbSystem.ble_start', ret: :nonzero },
  { method: 'FmrbSystem.ble_state' },
  { method: 'FmrbSystem.ble_settings_window(seconds)' },
  { method: 'FmrbSystem.ble_settings_left' }
].freeze

# The records the Spinel kernel reads from main/kernel/fmrb_spx_kernel.c
# (FmrbSpx; doc/archive/app_base_unify B7), in the same form as SPX_RECORDS. gen.rb
# writes their C structs into the same header and the readers into
# main/ruby/spinel/fmrb_gen/fmrb_kernel_records.rb, which
# tools/spinel/gen_kernel_combined.rb puts right after
# fmrb_kernel_base_spinel.rb (class FmrbKernel reopened). Three more field
# options, which only these use:
#
#   [:flags, :bits, { bits: { key: mask, ... }, cflag: 'PREFIX' }]
#            one byte read into the local flags, each key (mask & flags) != 0;
#            the C header gets #define PREFIX_KEY mask
#   guard: true
#            not in the Hash: nil also when the byte is 0 (a valid byte)
#   local: 'v', expr: '...'
#            the value read into the local v first, the Hash gets expr
SPX_KERNEL_RECORDS = [
  { method: 'FmrbKernel#_get_window_list', call: 'FmrbSpx.fmrb_spx_windows_snapshot', list: true,
    ctype: 'fmrb_spx_kernel_window_t',
    fields: [[:pid, :u8], [:z_order, :u8],
             [:flags, :bits, { bits: { fullscreen: 0x01, resizable: 0x02, frameless: 0x04 },
                               cflag: 'FMRB_SPX_WIN_FLAG' }],
             [:drag, :u8], [:x, :u16], [:y, :u16], [:width, :u16], [:height, :u16],
             [:min_width, :u16], [:min_height, :u16], [:app_name, :name, 32]] },
  # vm_type: the index into FmrbKernel::APP_INFO_VM_TYPES the shim writes.
  { method: 'FmrbKernel#_get_app_info(pid)', call: 'FmrbSpx.fmrb_spx_app_info_snapshot(pid)', nil: true,
    ctype: 'fmrb_spx_kernel_app_info_t',
    fields: [[:valid, :u8, { guard: true }], [:fullscreen, :bool],
             [:vm_type, :u8, { local: 'vm_idx',
                               expr: 'vm_idx < APP_INFO_VM_TYPES.size ? APP_INFO_VM_TYPES[vm_idx] : :unknown' }],
             [:load_mode, :u8], [:name, :name, 32], [:path, :name, 128],
             [:fullscreen_switchable, :bool], [:headless, :bool], [:expected_stop, :bool]] },
  { method: 'FmrbKernel#_get_last_error', call: 'FmrbSpx.fmrb_spx_last_error', nil: true,
    ctype: 'fmrb_spx_kernel_last_error_t',
    fields: [[:name, :name, 64], [:error, :name, 1024]] }
].freeze
