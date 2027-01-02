# Family mruby OS - Kernel Main Loop
# This is the core of the Family mruby OS, running at 60Hz
#
# Modules (loaded from fmrb_kernel/ subdirectory):
#   WindowManagerMixin  - Window list, hit testing, z-order
#   InputRouterMixin    - HID event routing and coordinate transformation
#   AppLifecycleMixin   - Fullscreen, suspend/resume, app termination
#   AudioHandlerMixin   - Audio message forwarding to host task
#   KeysDesktopMixin    - Apps full screen under the keyboard-only desktop's bar
#   ParkWaitMixin       - The moment an app is given before it is suspended

# Per-message trace logging on the kernel's hot paths (message receive,
# audio forward). Off by default: even when the C log level discards the
# line, the Ruby-side string interpolation runs and allocates (~213B per
# message -- at 300 MIDI msg/s that alone forced several GC collections per
# second; see doc/spinel_aot/spinel_gc_notes.md). Flip to true only while
# debugging message flow.
KERNEL_TRACE = false

# FmrbKernelImpl extends FmrbKernel with application-level kernel logic
class FmrbKernelImpl < FmrbKernel
  include WindowManagerMixin
  include InputRouterMixin
  include AppLifecycleMixin
  include AudioHandlerMixin
  include KeysDesktopMixin
  include ParkWaitMixin

  # Constants
  MIN_WINDOW_WIDTH = 50
  MIN_WINDOW_HEIGHT = 50

  # The two service lists. Either one is reason enough to start the service
  # host; neither means the machine has no services and none is started.
  SERVICES_SYS_TOML = "/etc/services.toml"
  SERVICES_USR_TOML = "/home/services.toml"

  # Moving an app over Asterism (doc/checkpoint F5). The transfer app holds
  # this machine's Asterism session for it: it carries images out, and takes
  # them in when this machine accepts them (RECEIVE_CONF names who may send:
  # the user's, else the system's RECEIVE_CONF_SYS). It is started at boot
  # when receiving is on there (enabled = true), and when a move is asked.
  # Built into the firmware (fmrb_app_spawner.c); its path in ps is this name.
  TRANSFER_APP = "default/transfer"
  RECEIVE_CONF = "/home/asterism/receive.toml"
  RECEIVE_CONF_SYS = "/etc/asterism/receive.toml"
  ASTERISM_DIR = "/home/asterism"
  # A move's steps (@mv_stage) and how long each may take (ms). The hold is
  # the image's (MOVE_HOLD_MS unless the asker gave one); the transfer app
  # may need a while to connect (a TLS handshake takes 10-20 s).
  MV_NONE = 0
  MV_TRANSFER = 1   # waiting for the transfer app to connect
  MV_CALLS = 2      # the app lists the methods it calls
  MV_CHECK = 3      # the destination looks them up
  MV_WRITE = 4      # the app writes its image and holds
  MV_SEND = 5       # the image is carried and started there
  MOVE_HOLD_MS = 10000
  MV_TRANSFER_MS = 30000
  MV_CALLS_MS = 5000
  MV_CHECK_MS = 15000
  MV_WRITE_MS = 8000

  def initialize()
    Log.info("initialize")
    @app_list = []
    @window_order = []
    @window_list = []

    # Apps whose spawn asked for fullscreen even though their own .app.toml
    # does not (kernel "spawn" with "fullscreen"). Emptied in on_app_started.
    @spawn_fullscreen_pids = []

    # Service host restart bookkeeping (note_service_host_death). The deadline
    # is 0 rather than nil for "nothing pending", so the ivar holds one type.
    @service_crashes = []
    @service_respawn_at = 0
    # pid of the running service host, 0 when there is none. Recognised by pid
    # rather than by name: at exit the slot may already be free, and the name
    # lives in the slot.
    @service_host_pid = 0

    # Single-app boot (boot_mode = "app", see start_single_app): the app's
    # path, the pid it runs as (0 when it is not running), how many times it
    # has died, and when to start it again (0 = nothing pending). The last
    # error it reported is kept for the give-up screen.
    @single_app_path = ""
    @single_app_pid = 0
    @single_app_deaths = 0
    @single_app_retries = 0
    @single_app_respawn_at = 0
    @single_app_error = ""
    # Also boot_mode = "app": true once the kernel has started that way. An
    # app launched by other means (the development /app/launch) that dies
    # covers the screen with its error instead of vanishing
    # (note_launched_app_death); the next app to come up takes it down. The
    # last error reported, and by which pid, is kept for that screen.
    @boot_app_mode = false
    @last_error_pid = -1
    @last_error_text = ""

    # HID (input) target tracking
    @hid_target_pid = nil  # Current HID target (focused window)
    @notified_focus_pid = -1  # Last focus reported to the desktop (-1 = none yet)
    @focus_app_pid = -1    # Who has it as far as the apps are told (-1 = nobody)
    @focus_notes = []      # on_blur / on_focus not sent yet (note_focus)
    # pid => HID target before that app was launched, kept until the app shows
    # its window (after_spawn / on_app_started / cleanup_terminated_app).
    @launch_prev_hid = {}

    # Mouse button state (for click event routing)
    @mouse_down_pid = nil  # Window where mouse_down occurred

    # Mouse capture state (for drag and resize only)
    @capture_pid = nil     # Window that captured mouse
    @capture_mode = nil    # :drag, :resize, :press, :grab, :long, :max, :taken, or nil

    # Drag state (only valid when @capture_mode == :drag, or :press / :grab
    # for an anywhere-drag: the press held back, then the drag)
    @drag_offset_x = 0
    @drag_offset_y = 0
    @drag_min_y = 0
    @drag_moved = false
    # Anywhere-drag: where the held press went down, and the press itself
    # (sent to the app at mouse_up if the press turns out to be a click)
    @press_x = 0
    @press_y = 0
    @press_data = ""
    # When it went down, and whether holding it still may make a long press
    # (a frameless window with a Ruby base)
    @press_ms = 0
    @press_long_ok = false

    # Resize state (only valid when @capture_mode == :resize)
    @resize_start_width = 0
    @resize_start_height = 0
    @resize_start_x = 0
    @resize_start_y = 0

    # The last press on a resizable window's title, for a double-click: whose
    # (-1: none), when and where, and where the window was
    @title_pid = -1
    @title_ms = 0
    @title_x = 0
    @title_y = 0
    @title_win_x = 0
    @title_win_y = 0

    # Window list optimization
    @window_list_dirty = true
    # fmrb_app_window_list_gen when the list was read (-1: never)
    @window_list_gen = -1

    # Desktop overlay state (dropdown menu)
    @desktop_overlay_active = false
    @desktop_overlay_rect = { x: 0, y: 0, w: 0, h: 0 }
    # The overlay takes no keys (the error dialog): a click in it keeps the focus.
    @desktop_overlay_keyless = false
    # The error dialog holds the keyboard while it is up (Return closes it):
    # whether it does, and who had the keyboard before (given back on close).
    @overlay_keys_held = false
    @overlay_keys_prev = nil
    @desktop_pid = nil

    # Fullscreen mode state. @fs_stack is the real state (nesting: a fullscreen
    # app can run another one); @fullscreen_pid mirrors its top and
    # @suspended_pids the union of the frames. See app_lifecycle.rb.
    @fs_stack = []
    @fullscreen_pid = nil
    @parked_fullscreen_pid = nil  # Fullscreen app parked by Ctrl+Tab (suspended, canvas hidden)
    @file_select_unpark = nil     # Fullscreen app parked to show the file dialog
    @pending_unpark = nil         # Parked app to bring back once ...
    @pending_unpark_after = nil   # ... this terminating app has released its slot
    @pending_unpark_tries = 0
    # An app that failed has the desktop's error dialog shown before the parked
    # app comes back (flush_pending_unpark): the pid that reported an error
    # (-1: none), whether the unpark waits for the dialog to close, and until
    # when it waits for word from the dialog (0: it is up, or has closed).
    @error_pid = -1
    @unpark_wait_dialog = false
    @error_dialog_by = 0
    @suspended_pids = []
    # Fullscreen app the display has switched the screen for (sync_screen_mode).
    @screen_mode_pid = nil
    # The keyboard-only desktop's state (keys_desktop.rb); off until that
    # desktop announces itself.
    keys_init
    # An app on its way to being suspended (park_wait.rb).
    park_wait_init

    # Deferred "open this file in the app I just spawned" (spawn open_path).
    # A freshly spawned app registers its message queue only once its task
    # runs, so the first send is dropped; tick_process retries until it lands.
    @open_path_pid = nil
    @open_path = nil
    @open_path_line = 0
    @open_path_tries = 0
    # The running editor (one at a time; a second request goes to it). -1 when
    # none is known; checked against the app's name before use.
    @editor_pid = -1

    # PUB/SUB topic subscriptions: {"topic" => [pid1, pid2, ...]}
    @subscriptions = {}

    # The app being written to a checkpoint image (doc/checkpoint): its pid
    # (-1 = none), whether to start the image again once it has closed, and
    # the image's path once the app has written it, and the app that asked
    # (-1: a tool through the debug server, which reads the answer in C).
    @ckpt_pid = -1
    @ckpt_restart = false
    @ckpt_path = ""
    @ckpt_reply = -1
    # A move (F2, D15): the app is held once written for up to @ckpt_hold ms,
    # until it is told to close or to go on; @ckpt_held_until is when the
    # kernel lets it go on by itself (0: not held).
    @ckpt_hold = 0
    @ckpt_held_until = 0
    # A move over Asterism (F5, start_move): the app (-1 = none), the
    # destination's node ID, the app that asked (-1: a tool through the debug
    # server, which reads the answer in C), the hold, the step and when it
    # runs out, and when the move began (for the log).
    @mv_pid = -1
    @mv_to = ""
    @mv_reply = -1
    @mv_hold = 0
    @mv_stage = MV_NONE
    @mv_until = 0
    @mv_t0 = 0
    # A move given up here (the app went on) whose image may still come up
    # there: that copy is stopped when the transfer app says it did.
    @mv_late_to = ""
    # The transfer app: its pid (-1 = not running), whether it is connected,
    # and why not (its last word).
    @xfer_pid = -1
    @xfer_ready = false
    @xfer_reason = ""
    # The remote shell has a session open (doc/remote_shell): the desktop's
    # mark, taken down when the transfer app ends without saying so.
    @rshell_open = false

    # Periodic cleanup tracking
    @tick_count = 0
    @last_cleanup_tick = 0
    @cleanup_interval = 10  # Check every 10 ticks (about 167ms at 60Hz)

    # HID latency stats, reported every 1000 events (engine comparison;
    # board_millis is ms-resolution, so spikes show up in max and the
    # threshold counters rather than in the sum)
    @hid_lat_n = 0
    @hid_lat_sum = 0
    @hid_lat_max = 0
    @hid_lat_ge1 = 0
    @hid_lat_ge5 = 0
    @hid_lat_ge10 = 0
    @hid_lat_gt25 = 0

    _init
    Log.info("Tick = #{@tick}")
    Log.info("Max App Number = #{@max_app_num}")
    _set_ready
  end

  # Maximum non-blocking messages drained per tick after the first, so a flood
  # (e.g. 100 Hz mouse move) cannot starve tick_process. Matches the old _spin
  # "drain multiple messages per tick" behavior with a bound.
  MSG_DRAIN_BURST = 64

  def msg_handler(msg) # called from main_loop (control inversion)
    Log.debug("Received message: type=#{msg[:type]}, src_pid=#{msg[:src_pid]}, data_size=#{msg[:data].length}") if KERNEL_TRACE

    case msg[:type]
    when FmrbConst::MSG_TYPE_APP_CONTROL
      handle_app_control(msg)
    when FmrbConst::MSG_TYPE_HID_EVENT
      handle_hid_event(msg)
    when FmrbConst::MSG_TYPE_APP_GFX
      Log.debug("Graphics message (not implemented)")
    when FmrbConst::MSG_TYPE_APP_AUDIO
      handle_audio_message(msg)
    else
      Log.warn("Unknown message type: #{msg[:type]}")
    end
  end

  # Why the last _spawn_app_req failed, as a sentence for the user. The code is
  # the fmrb_err.h value the C spawner returned (@last_spawn_err, set by both
  # engines' bindings). Every code of fmrb_err.h has a sentence (the Japanese
  # ones are the desktop's: system_desktop/i18n.rb, spawn_err_*); a code this
  # does not know keeps its number rather than having a cause invented for it
  # -- the dialog used to blame a missing .toml for every failure, which sent
  # us looking in the wrong place twice.
  def spawn_error_reason
    case @last_spawn_err
    when -11 # FMRB_ERR_NO_POOL
      "No large memory pool is free. Close another large app and try again."
    when -10 # FMRB_ERR_READ_ONLY
      "The place it is in cannot be written to."
    when -9  # FMRB_ERR_NO_RESOURCE
      "No free app slot. Close a running app and try again."
    when -8  # FMRB_ERR_INVALID_STATE
      "The system is not ready to start an app now."
    when -7  # FMRB_ERR_NOT_FOUND
      "The file is missing, or it is a name no built-in app has."
    when -6  # FMRB_ERR_FAILED
      "The app could not be started. See the log for the reason."
    when -5  # FMRB_ERR_BUSY
      "It is already running, or busy. Try again later."
    when -4  # FMRB_ERR_NOT_SUPPORTED
      "This machine cannot run this kind of app."
    when -3  # FMRB_ERR_TIMEOUT
      "Starting it took too long."
    when -2  # FMRB_ERR_NO_MEMORY
      "Not enough memory to start it. Close a running app and try again."
    when -1  # FMRB_ERR_INVALID_PARAM
      "The path is not usable (too long, or empty)."
    else
      "Spawn failed (error=#{@last_spawn_err})."
    end
  end

  # "PID n (its name)" for a log line about a message an app sent. A message
  # the kernel cannot read is dropped whole (it has no "cmd" to answer), so
  # the log is the only place the sender is named (report/t8d.md).
  def who_sent(pid)
    info = _get_app_info(pid)
    name = info ? info[:name].to_s : ""
    name.empty? ? "PID #{pid}" : "PID #{pid} (#{name})"
  end

  def handle_app_control(msg)
    data_binary = msg[:data]
    pid = msg[:src_pid]

    # Deserialize msgpack data
    begin
      data = MessagePack.unpack(data_binary)
    rescue => e
      Log.error("Failed to unpack msgpack data from #{who_sent(pid)}; the message is dropped: #{e}")
      return
    end

    # Data should be a Hash with "cmd" key (use strings, not symbols for VM-to-VM communication)
    unless data.is_a?(Hash) && data.key?("cmd")
      Log.error("Invalid app control message format (expected Hash with 'cmd')")
      Log.error("Received: #{data.inspect}")
      return
    end

    cmd = data["cmd"]

    case cmd
    when "spawn"
      app_name = data["app_name"] || data["app"] || ""
      Log.info("Spawn request from pid=#{pid}: #{app_name}")

      # The editor runs once and holds several files: asked for again, the
      # running one gets the file and comes to the front.
      # open_line (from 1): the line the editor goes to, 0 for none.
      want_line = data["open_line"]
      open_line = want_line.is_a?(Integer) ? want_line : 0
      return if hand_to_running_editor(app_name, pid, data["open_path"], open_line)

      new_pid = _spawn_app_req(app_name)
      if new_pid
        Log.info("App #{app_name} spawned successfully with PID #{new_pid}")
        # Optional "open_path": hand a file to the new app as a file_selected
        # control message. The requester cannot do this itself when the new app
        # is fullscreen -- entering fullscreen suspends the requester, so its
        # own deferred relay would never run. Delivery is deferred to
        # tick_process because the new app has no message queue yet.
        open_path = data["open_path"]
        if open_path
          @open_path_pid = new_pid
          @open_path = open_path
          @open_path_line = open_line
          @open_path_tries = 0
        end
        # Optional "fullscreen": run this app full screen whatever its own
        # .app.toml asks for. The service host uses it to boot straight into
        # one app.
        remember_spawn_fullscreen(new_pid) if data["fullscreen"]
        # Tell the requester which pid it got. The service host needs it to
        # recognise its own app in app/died; the launcher and the shell ignore
        # the reply. Symmetric with run_result on the "run" path.
        spawned = { "cmd" => "spawn_result", "app" => app_name, "pid" => new_pid }
        _send_raw_message(pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(spawned))
        after_spawn(new_pid)
      else
        Log.error("Failed to spawn app: #{app_name}")
        # Let the desktop show an error dialog to the user
        if @desktop_pid || pid == @xfer_pid
          reason = spawn_error_reason
          # The code goes too: the desktop words the reason in the user's
          # language from it (ErrorDialogMixin#spawn_failed_text).
          data = MessagePack.pack({"cmd" => "spawn_failed", "app" => app_name,
                                   "reason" => reason, "code" => @last_spawn_err})
          _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, data) if @desktop_pid
          # The transfer app hears it too: the remote shell's open waits for
          # the result (doc/remote_shell).
          _send_raw_message(pid, FmrbConst::MSG_TYPE_APP_CONTROL, data) if pid == @xfer_pid
        end
      end
    when "spawned"
      # A spawn that did not come through this handler: the debug daemon (and
      # anything else on the C API) calls fmrb_app_spawn_app directly, and the
      # app then came up without the keyboard. The C side reports the new pid
      # here so it gets the same follow-up. Skipped when this handler already
      # did it for that pid.
      new_pid = data["pid"]
      if new_pid && new_pid != @hid_target_pid
        Log.info("Spawn notification for pid=#{new_pid} (spawned outside the kernel)")
        after_spawn(new_pid)
      end
    when "run"
      # Editor RUN (F5): run a file, replacing the instance the requester
      # started last time.
      run_path = (data["path"] || "").to_s
      prev_pid = data["prev_pid"]
      prev_info = prev_pid ? _get_app_info(prev_pid) : nil
      # Only stop something that is still a user app: a pid the requester ran
      # earlier may have exited and had its slot taken by an unrelated app, and
      # a requester must never be able to stop the desktop or itself this way.
      prev_stoppable = prev_info && prev_pid != pid && run_path_allowed?(prev_info[:path].to_s)

      # Kept in a local rather than negated in place: Spinel's codegen emits the
      # call's hoisted temporaries inside the if condition when a call sits
      # under a unary "!", which does not compile (ruby_writing_constraints B).
      run_allowed = run_path_allowed?(run_path)

      # A fullscreen requester has suspended everything else, the instance we
      # are about to stop included -- and a suspended app never reads its queue,
      # so the "stop" would sit there forever: no exit, no reload, the editor
      # left saying "Running" from behind its own fullscreen. Park the requester
      # first. That resumes what its frame covered (the desktop and the old
      # instance, which can now process the stop) and is where a Run from
      # fullscreen wants to end up anyway: desktop back, keyboard on the app
      # that starts. The editor comes back to fullscreen when that app closes,
      # the same way it does for a Run with nothing to stop.
      if run_allowed && prev_stoppable && @fullscreen_pid == pid
        parkable = can_park_fullscreen?(pid)
        if parkable
          Log.info("Run from fullscreen pid=#{pid}: parking so PID #{prev_pid} can stop")
          park_fullscreen
        else
          # Nothing can wake the old instance, so stopping it would hang the
          # Run. Leave it alone and let the spawn below report the real problem.
          Log.warn("Run from fullscreen pid=#{pid}: cannot park, leaving PID #{prev_pid} running")
          prev_stoppable = false
        end
      end

      if !run_allowed
        Log.warn("Run request from pid=#{pid} rejected: #{run_path}")
        reply_run_result(pid, run_path, nil)
      elsif prev_stoppable
        # Stop the old instance and spawn from the exit notification, so its
        # memory pool is released before the new instance asks for one.
        Log.info("Run: stopping PID #{prev_pid} first, then #{run_path}")
        @pending_reload = { path: run_path, requester: pid }
        stop_data = MessagePack.pack({ "cmd" => "stop" })
        _send_raw_message(prev_pid, FmrbConst::MSG_TYPE_APP_CONTROL, stop_data)
      else
        new_pid = _spawn_app_req(run_path)
        if new_pid
          Log.info("Run: spawned #{run_path} as PID #{new_pid}")
          after_spawn(new_pid)
        else
          Log.error("Run: failed to spawn #{run_path}: #{spawn_error_reason}")
        end
        reply_run_result(pid, run_path, new_pid)
      end
    when "exit"
      Log.info("App exit notification from pid=#{pid}")
      # The app says whether it was asked to end. Carried in the message
      # because a kill can free the slot before this is handled.
      cleanup_terminated_app(pid, data["expected"] ? true : false)
      restart_from_checkpoint(pid)
      note_move_exit(pid)
    when "checkpoint"
      # Someone asks for an app's checkpoint image: a tool (the debug server's
      # "checkpoint") or an app (FmrbApp.checkpoint: the shell, or the
      # app itself), always through the C side (fmrb_app_checkpoint.c), which
      # names the app to answer in "from". See start_checkpoint.
      start_checkpoint(data["pid"], data["restart"] ? true : false, (data["from"] || -1).to_i,
                       (data["hold"] || 0).to_i)
    when "checkpoint_done"
      note_checkpoint_done(pid, data["path"].to_s)
    when "checkpoint_refused"
      note_checkpoint_refused(pid, data["reason"].to_s)
    when "checkpoint_held"
      note_checkpoint_held(pid, data["path"].to_s)
    when "checkpoint_finish"
      # A tool says where a held app's image went (the debug server's
      # checkpoint_finish): the app closes, or goes on. See finish_checkpoint.
      finish_checkpoint((data["pid"] || -1).to_i, data["close"] ? true : false, data["reason"].to_s)
    when "checkpoint_continued"
      note_checkpoint_continued(pid, data["reason"].to_s)
    when "restore"
      # Start an image (the debug server's restore, the transfer app: the
      # receiving side of a move). The C side answers the asker once it is
      # restored.
      restore_checkpoint(data["path"].to_s)
    when "move"
      # Move an app to another machine over Asterism (F5): a tool (the debug
      # server's "move") or an app (FmrbApp.move), through the C side. See
      # start_move.
      start_move((data["pid"] || -1).to_i, data["to"].to_s, (data["from"] || -1).to_i,
                 (data["hold"] || 0).to_i)
    when "checkpoint_calls"
      note_checkpoint_calls(pid, data["path"].to_s)
    when "transfer_ready"
      note_transfer_ready(pid, data["node"].to_s)
    when "transfer_down"
      note_transfer_down(pid, data["reason"].to_s)
    when "rshell_state"
      note_rshell_state(pid, data["on"] ? true : false)
    when "move_checked"
      note_move_checked(pid, data["ok"] ? true : false, data["reason"].to_s, data["missing"].to_s)
    when "move_sent"
      note_move_sent(pid, data["ok"] ? true : false, (data["pid"] || -1).to_i, data["reason"].to_s,
                     data["missing"].to_s)
    when "file_select"
      # Forward file select request to desktop
      if @desktop_pid
        @file_select_requester = pid
        @file_select_prev_hid_target = @hid_target_pid
        # The dialog is drawn by the desktop, which is suspended while a
        # fullscreen app is up: the request would have been answered by an
        # invisible dialog. Park the fullscreen app so the desktop can draw, and
        # remember to bring it back when the selection comes in.
        if @fullscreen_pid == pid && can_park_fullscreen?(pid)
          Log.info("File select from fullscreen pid=#{pid}: parking for the dialog")
          park_fullscreen
          @file_select_unpark = pid
        end
        # Redirect keyboard input to desktop for filename entry
        _set_hid_target(@desktop_pid)
        @hid_target_pid = @desktop_pid
        fwd = { "cmd" => "file_select", "mode" => data["mode"] || "open", "requester_pid" => pid,
                "dir" => (data["dir"] || "").to_s, "types" => (data["types"] || "").to_s,
                "name" => (data["name"] || "").to_s }
        binary = MessagePack.pack(fwd)
        # The name of the app that asks: the desktop remembers the folder it
        # last chose in. Left out when the message has no room for it (176
        # bytes, see clip): a longer one would not be sent at all.
        info = _get_app_info(pid)
        app_name = info ? info[:name].to_s : ""
        if app_name.bytesize > 0 && binary.bytesize + app_name.bytesize + 6 <= 176
          fwd["app"] = app_name
          binary = MessagePack.pack(fwd)
        end
        _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, binary)
        Log.info("File select request from pid=#{pid} forwarded to desktop, HID -> desktop")
      end
    when "file_select_result"
      # Forward result back to requester app
      target = data["target_pid"] || @file_select_requester
      if target
        result = { "cmd" => "file_selected", "path" => data["path"], "mode" => data["mode"] }
        binary = MessagePack.pack(result)
        _send_raw_message(target, FmrbConst::MSG_TYPE_APP_CONTROL, binary)
        Log.info("File select result: path=#{data["path"]} -> pid=#{target}")
        # Restore HID target
        if @file_select_prev_hid_target
          _set_hid_target(@file_select_prev_hid_target)
          @hid_target_pid = @file_select_prev_hid_target
          Log.info("HID target restored to pid=#{@file_select_prev_hid_target}")
        end
        @file_select_requester = nil
        @file_select_prev_hid_target = nil
        # Back to fullscreen if the dialog interrupted it (unpark also takes the
        # keyboard, so it has to run after the restore above).
        if @file_select_unpark
          back = @file_select_unpark
          @file_select_unpark = nil
          unpark_fullscreen if back == @parked_fullscreen_pid
        end
      end
    when "enter_fullscreen"
      # A running app asking for the whole screen (editor F11). Same VM, so the
      # buffer survives; see request_enter_fullscreen. Under the keys desktop
      # every app already is, and stays.
      request_enter_fullscreen(pid) unless @keys_mode
    when "exit_fullscreen"
      request_exit_fullscreen(pid) unless @keys_mode
    when "overlay_state"
      @desktop_overlay_active = data["active"] || false
      @desktop_overlay_keyless = data["keyless"] || false
      @desktop_overlay_rect = {
        x: data["rect_x"] || 0, y: data["rect_y"] || 0,
        w: data["rect_w"] || 0, h: data["rect_h"] || 0
      }
      Log.info("Desktop overlay: active=#{@desktop_overlay_active} keyless=#{@desktop_overlay_keyless}")
      if error_dialog_up?
        @error_dialog_by = 0
      elsif data["opening"] == true
        # It closed to open the place of the error in the editor: a fullscreen
        # editor comes back with that request (focus_app_pid), not before the
        # desktop has sent it.
        wait_for_error_dialog
      end
      if @desktop_overlay_active && data["take_keys"] == true
        overlay_take_keys
      else
        overlay_give_keys_back
      end
    when "system_interrupt"
      # Reserved key (Ctrl-Q, intercepted in host_task before routing so the app
      # never sees it): close the app that owns the keyboard. Without this a
      # fullscreen .bas cannot be left at all -- every key goes to it and it
      # covers the screen.
      #
      # An app started from /app or /home is stopped outright. A built-in has no
      # path and must not be stopped from under the user -- the editor owns an
      # unsaved-changes dialog -- so it gets "quit_request" instead and decides
      # for itself (the default in FmrbApp is to stop, so built-ins that hold no
      # state still close on Ctrl+Q). The desktop is never closed this way.
      # Leaving fullscreen is the last-resort fallback when there is no app to
      # ask, e.g. the target vanished.
      Log.info("System interrupt (Ctrl+Q)")
      target = @hid_target_pid
      info = target ? _get_app_info(target) : nil
      if info && run_path_allowed?(info[:path].to_s)
        Log.info("Ctrl-Q: stopping pid=#{target} (#{info[:path]})")
        stop_data = MessagePack.pack({ "cmd" => "stop" })
        _send_raw_message(target, FmrbConst::MSG_TYPE_APP_CONTROL, stop_data)
      elsif info && target != @desktop_pid
        Log.info("Ctrl-Q: quit request to built-in pid=#{target}")
        quit_data = MessagePack.pack({ "cmd" => "quit_request" })
        _send_raw_message(target, FmrbConst::MSG_TYPE_APP_CONTROL, quit_data)
      elsif @fullscreen_pid
        exit_fullscreen
      end
    when "reload_confirm"
      # App requests reload confirmation via desktop dialog
      ask_reload(pid)
    when "window_menu"
      # A right click on a window's title bar, or a right click or a long
      # press on a frameless window (doc/window_menu): the app's base asks,
      # the desktop draws the menu. See open_window_menu.
      open_window_menu(pid, data)
    when "window_reload"
      # Reload chosen in the window menu: the same question as before.
      ask_reload((data["target"] || -1).to_i) if pid == @desktop_pid
    when "close_confirm"
      # A frameless window was held still for a second (doc/frameless_window/
      # W3b): the app's base asks for "Close <name>?" before it closes. The
      # desktop words it in the user's language and, on Yes, answers with
      # "close_confirmed".
      info = _get_app_info(pid)
      if info && @desktop_pid
        fwd = { "cmd" => "close_confirm", "pid" => pid,
                "name" => (info[:name] || "App").to_s }
        _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL,
                          MessagePack.pack(fwd))
      end
    when "apps_installed"
      # An app was placed in /app/usr (the transfer app's install, doc/
      # wasm_apps W6): the desktop reads the launcher's list again.
      if @desktop_pid
        fwd = { "cmd" => "apps_installed", "name" => data["name"].to_s }
        _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(fwd))
      end
    when "close_confirmed"
      # Yes on that question. The app gets the same quit request a long press
      # gave it directly before (on_quit_request, which closes unless the app
      # overrides it). Only the desktop answers, and only for the app still
      # in that slot under the same name.
      close_pid = data["close_pid"]
      close_name = data["close_name"]
      if pid == @desktop_pid && close_pid
        info = _get_app_info(close_pid)
        if info && (info[:name] || "App").to_s == close_name.to_s
          Log.info("Close confirmed: quit request to pid=#{close_pid}")
          quit_data = MessagePack.pack({ "cmd" => "quit_request" })
          _send_raw_message(close_pid, FmrbConst::MSG_TYPE_APP_CONTROL, quit_data)
        end
      end
    when "reload"
      # Confirmed reload: stop app and re-spawn
      reload_pid = data["reload_pid"]
      reload_path = data["reload_path"]
      if reload_pid && reload_path
        Log.info("Reload: stopping PID #{reload_pid}, will respawn #{reload_path}")
        @pending_reload = { path: reload_path }
        # Send stop to the target app
        stop_data = MessagePack.pack({ "cmd" => "clear_and_stop" })
        _send_raw_message(reload_pid, FmrbConst::MSG_TYPE_APP_CONTROL, stop_data)
      end
    when "app_started"
      # Sent by fmrb_app_notify_started when the app has its main canvas: the
      # first moment any runtime can be said to have started.
      on_app_started(data["pid"] || pid)

    when "app_error"
      err = _get_last_error
      if err
        Log.error("App '#{err[:name]}': #{err[:error]}")
        @single_app_error = err[:error].to_s if pid == @single_app_pid
        @last_error_pid = pid
        @last_error_text = err[:error].to_s
        # The error dialog replaces the indicator; the app may keep running
        # (a runtime exception) or be about to die (a compile error), and
        # either way it is no longer "starting".
        clear_starting(pid)
        if @desktop_pid
          @error_pid = pid
          wait_for_error_dialog
          fwd = { "cmd" => "show_error" }
          binary = MessagePack.pack(fwd)
          _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, binary)
        end
      end
    when "focus_app"
      target_pid = data["pid"]
      focus_app_pid(target_pid, pid) if target_pid
    when "cycle_focus"
      # Ctrl+Tab (intercepted in host_task, works even in fullscreen). Under
      # the keys desktop it is the switcher key, and the desktop draws it.
      if @keys_mode
        keys_open_switcher
      else
        handle_cycle_focus
      end
    when "park_ready"
      note_park_ready(pid, (data["seq"] || -1).to_i)
    when "kill"
      # Asked for by the shell ("kill <pid>") and the monitor's task page.
      # Cooperative only -- see handle_kill_request.
      handle_kill_request(pid, data["pid"])
    when "subscribe"
      topic = data["topic"]
      if topic
        # (Spinel has no `hash[k] ||= v` / IndexOrWriteNode; use an explicit form)
        @subscriptions[topic] = [] unless @subscriptions[topic]
        @subscriptions[topic] << pid unless @subscriptions[topic].include?(pid)
        Log.info("PID #{pid} subscribed to '#{topic}'")
      end
    when "unsubscribe"
      topic = data["topic"]
      subs = @subscriptions[topic]
      if topic && subs
        # Rebuild without pid instead of Array#delete: subs is a poly hash value,
        # and Spinel mis-dispatches poly-receiver .delete to String#delete.
        kept = []
        subs.each { |sp| kept << sp unless sp == pid }
        if kept.empty?
          @subscriptions.delete(topic)
        else
          @subscriptions[topic] = kept
        end
        Log.info("PID #{pid} unsubscribed from '#{topic}'")
      end
    when "publish"
      topic = data["topic"]
      payload = data["data"]
      subscribers = @subscriptions[topic]
      if subscribers && subscribers.length > 0
        fwd = {"cmd" => "topic_data", "topic" => topic, "data" => payload, "src_pid" => pid}
        binary = MessagePack.pack(fwd)
        # while, not each: a publisher can send at any rate it likes (a MIDI or
        # sensor topic streams), and passing a block costs ~0.4 ms per call.
        si = 0
        while si < subscribers.size
          sub_pid = subscribers[si]
          si += 1
          next if sub_pid == pid
          _send_raw_message(sub_pid, FmrbConst::MSG_TYPE_APP_CONTROL, binary)
        end
      end
    when "reboot"
      Log.info("Reboot requested by PID #{pid}; forwarding to desktop")
      # Desktop VM has FmrbSystem.reboot available; route there to perform the
      # actual esp_restart/exit. Keeping the kernel VM agnostic to FmrbApp.
      if @desktop_pid
        fwd = { "cmd" => "do_reboot" }
        binary = MessagePack.pack(fwd)
        _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, binary)
      end
    when "power"
      forward_power(pid, data)
    else
      handled = keys_control(cmd, pid, data)
      Log.warn("Unknown app control command: #{cmd}") unless handled
    end
  end

  # ---- moving an app (doc/checkpoint) ----
  #
  # The kernel holds the steps: it asks the app for its image, and starts the
  # image again once the app has closed. The app writes the image itself, in
  # its own task, at the first safe point after its message wait (the C side,
  # main/app/fmrb_app_checkpoint.c), then closes as asked. One app at a time.
  #
  # A move to another program (F2, D15) asks with a hold: once written the app
  # stays where the image was taken ("checkpoint_held"); the image is started
  # elsewhere, and a tool tells the kernel whether it is up there
  # ("checkpoint_finish"). The app then closes, or goes on when the other side
  # refused it. Nobody telling the kernel within the hold lets it go on too
  # (tick_checkpoint_hold).
  def start_checkpoint(target, restart, reply_to, hold)
    tpid = (target || -1).to_i
    info = _get_app_info(tpid)
    if info.nil?
      Log.warn("Checkpoint: no app with PID #{tpid}")
      reply_checkpoint(reply_to, tpid, false, "no app with PID #{tpid}")
      return nil
    end
    if @ckpt_pid >= 0
      Log.warn("Checkpoint: PID #{@ckpt_pid} is still being written; PID #{tpid} asked again")
    end
    Log.info("Checkpoint: asking PID #{tpid} (#{info[:name]}) for its image")
    @ckpt_pid = tpid
    @ckpt_restart = restart
    @ckpt_path = ""
    @ckpt_reply = reply_to
    @ckpt_hold = hold
    @ckpt_held_until = 0
    if hold > 0
      req = MessagePack.pack({ "cmd" => "checkpoint", "hold" => hold })
      _send_raw_message(tpid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    else
      req = MessagePack.pack({ "cmd" => "checkpoint" })
      _send_raw_message(tpid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    end
    nil
  end

  def note_checkpoint_held(pid, path)
    return nil if pid != @ckpt_pid
    Log.info("Checkpoint: PID #{pid} wrote #{path} and is held for up to #{@ckpt_hold} ms")
    @ckpt_path = path
    @ckpt_restart = false
    @ckpt_held_until = Machine.board_millis + @ckpt_hold
    move_send(path) if pid == @mv_pid && @mv_stage == MV_WRITE
    nil
  end

  # A held app closes (its image is up elsewhere) or goes on (it was refused
  # there, or could not be carried).
  def finish_checkpoint(tpid, close, reason)
    if tpid != @ckpt_pid || @ckpt_held_until == 0
      Log.warn("Checkpoint: PID #{tpid} is not held; nothing to finish")
      return nil
    end
    tell_held_app(close, reason)
  end

  def tell_held_app(close, reason)
    if close
      Log.info("Checkpoint: PID #{@ckpt_pid} closes; its image went on elsewhere")
    else
      Log.info("Checkpoint: PID #{@ckpt_pid} goes on (#{reason})")
    end
    @ckpt_held_until = 0
    msg = MessagePack.pack({ "cmd" => "checkpoint_finish", "close" => close, "reason" => reason })
    _send_raw_message(@ckpt_pid, FmrbConst::MSG_TYPE_APP_CONTROL, msg)
    nil
  end

  # Nobody said where the image went within the hold: the app goes on.
  def tick_checkpoint_hold
    return nil if @ckpt_held_until == 0
    return nil if Machine.board_millis < @ckpt_held_until
    tell_held_app(false, "no answer in #{@ckpt_hold} ms")
  end

  # The held app went on (told to, or by itself): the move is over.
  def note_checkpoint_continued(pid, reason)
    return nil if pid != @ckpt_pid
    Log.info("Checkpoint: PID #{pid} went on (#{reason})")
    if pid == @mv_pid
      # A move that was not answered within the hold: the transfer app stops
      # sending it (move_stop_send); an image already committed there may
      # still come up, and that copy is stopped then (note_move_sent).
      if @mv_stage == MV_SEND
        @mv_late_to = @mv_to
        move_stop_send
      end
      move_over(false, reason, -1, "")
    end
    @ckpt_pid = -1
    @ckpt_path = ""
    @ckpt_reply = -1
    @ckpt_hold = 0
    @ckpt_held_until = 0
    nil
  end

  def restore_checkpoint(path)
    new_pid = _spawn_app_req(path)
    if new_pid
      Log.info("Checkpoint: started #{path} as PID #{new_pid}")
      after_spawn(new_pid)
    else
      Log.error("Checkpoint: could not start #{path}: #{spawn_error_reason}")
    end
    nil
  end

  def note_checkpoint_done(pid, path)
    Log.info("Checkpoint: PID #{pid} wrote #{path}")
    if pid == @ckpt_pid
      @ckpt_path = path
      # (an app that asked for its own image is closing: nobody to tell)
      reply_checkpoint(@ckpt_reply, pid, true, path) if @ckpt_reply != pid
    end
    nil
  end

  def note_checkpoint_refused(pid, reason)
    Log.warn("Checkpoint: PID #{pid} refused: #{reason}")
    # A move's app refused to list its calls or to be written: it goes on
    # (it was not stopped), and the asker hears why.
    move_over(false, reason, -1, "") if pid == @mv_pid
    if pid == @ckpt_pid
      reply_checkpoint(@ckpt_reply, pid, false, reason)
      @ckpt_pid = -1
      @ckpt_path = ""
      @ckpt_reply = -1
    end
    nil
  end

  # Answer the app that asked (-1: a tool, which reads the answer in C).
  # "ok" with the image's path, or the reason it was refused.
  def reply_checkpoint(to, pid, ok, what)
    return nil if to < 0
    reply = if ok
              { "cmd" => "checkpoint_result", "pid" => pid, "ok" => true, "path" => what }
            else
              { "cmd" => "checkpoint_result", "pid" => pid, "ok" => false, "reason" => what }
            end
    _send_raw_message(to, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(reply))
    nil
  end

  # The app that wrote its image has closed: start the image (a .ckpt spawn
  # restores it and goes on where it stopped), when that was asked for.
  def restart_from_checkpoint(pid)
    return nil if pid != @ckpt_pid
    path = @ckpt_path
    again = @ckpt_restart
    @ckpt_pid = -1
    @ckpt_path = ""
    @ckpt_reply = -1
    @ckpt_hold = 0
    @ckpt_held_until = 0
    return nil if path.empty?
    return nil unless again
    new_pid = _spawn_app_req(path)
    if new_pid
      Log.info("Checkpoint: started #{path} again as PID #{new_pid}")
      after_spawn(new_pid)
    else
      Log.error("Checkpoint: could not start #{path}: #{spawn_error_reason}")
    end
    nil
  end

  # ---- moving an app over Asterism (doc/checkpoint F5) ----
  #
  # The kernel holds the steps (D14); the transfer app (TRANSFER_APP, an
  # mruby app built in: the kernel cannot hold an Asterism session) does the
  # talking to the other machine:
  #
  #   1. the transfer app is started and connected, when it is not yet
  #   2. the app lists the methods its program calls ("checkpoint_calls")
  #   3. the transfer app asks the destination whether its build has them
  #      ("move_check"): it refuses before anything is stopped when a name the
  #      app's .app.toml requires is missing, and names the others it lacks
  #   4. the app writes its image and holds where it was taken (F2's hold)
  #   5. the transfer app carries the image there and has it started
  #      ("move_send", Asterism::Transfer::Sender: the destination names the
  #      piece and how many go at once, the sha256 of the whole is checked
  #      there); once it is up there the app closes here (D15), otherwise it
  #      goes on from where it was held. When the hold runs out first, the
  #      transfer app gives the image up ("move_stop"), and a copy that was
  #      committed there already is stopped once it is up ("move_cancel")
  #
  # One move at a time (it shares @ckpt_* with the moves of F2). Each step has
  # a time limit; the hold bounds the last one, as in F2.
  def start_move(target, to, reply_to, hold)
    busy = @mv_pid >= 0 ? @mv_pid : @ckpt_pid
    if busy >= 0
      tell_untaken(target, reply_to, to, "another move is under way (PID #{busy})")
      return nil
    end
    info = _get_app_info(target)
    if info.nil?
      tell_untaken(target, reply_to, to, "no app with PID #{target}")
      return nil
    end
    @mv_pid = target
    @mv_to = to
    @mv_reply = reply_to
    @mv_hold = hold > 0 ? hold : MOVE_HOLD_MS
    @mv_t0 = Machine.board_millis
    @mv_late_to = ""
    Log.info("Move: PID #{target} (#{info[:name]}) to #{to}")
    if @xfer_ready
      move_ask_calls
    elsif start_transfer
      move_stage(MV_TRANSFER, MV_TRANSFER_MS)
    else
      move_over(false, "the transfer app could not be started: #{spawn_error_reason}", -1, "")
    end
    nil
  end

  # The transfer app, started when it is not running (at boot when this
  # machine takes images in, and for a move). Returns whether it runs.
  def start_transfer
    return true if @xfer_pid >= 0
    xpid = _spawn_app_req(TRANSFER_APP)
    if xpid
      @xfer_pid = xpid
      @xfer_ready = false
      @xfer_reason = "connecting"
      Log.info("Transfer app started (pid=#{xpid})")
      return true
    end
    Log.error("Failed to spawn the transfer app: #{spawn_error_reason}")
    false
  end

  # The transfer app started by something else (the development remote
  # control, the debug server, a shell): taken as the one the kernel runs.
  # It is single_instance, so start_transfer could not start a second one
  # and every move from here would fail while this one runs unknown.
  def adopt_transfer(pid)
    info = _get_app_info(pid)
    return nil unless info && info[:path].to_s == TRANSFER_APP
    @xfer_pid = pid
    Log.info("Transfer app adopted (pid=#{pid}, started outside the kernel)")
    nil
  end

  # At boot: a machine that takes files in keeps the transfer app up so that
  # others can reach it. Only then (2026-11-09 user): an ESP32 would
  # otherwise hold one more TLS connection for every machine with
  # credentials. Taking files in is the switch in receive.toml, not the
  # file being there (doc/asterism_file_transfer T7): enabled = true. The
  # other switch, send_enabled = true (doc/window_menu M2), keeps it up as
  # well: then it holds the list of the machines on the network for the
  # window menu's Send to. The third, rshell_enabled = true
  # (doc/remote_shell), keeps it up for the remote shell it holds.
  def spawn_transfer_if_receiving
    recv = receiving_enabled?
    snd = sending_enabled?
    rsh = rshell_enabled?
    return nil unless recv || snd || rsh
    start_transfer
    nil
  end

  # enabled = true in receive.toml (see transfer_conf_on?).
  def receiving_enabled?
    on = transfer_conf_on?("enabled")
    Log.info("Transfer: receiving is #{on ? 'on' : 'off'} (#{transfer_conf_path})")
    on
  end

  # send_enabled = true in receive.toml (doc/window_menu M2).
  def sending_enabled?
    on = transfer_conf_on?("send_enabled")
    Log.info("Transfer: sending is #{on ? 'on' : 'off'} (#{transfer_conf_path})")
    on
  end

  # rshell_enabled = true in receive.toml (doc/remote_shell).
  def rshell_enabled?
    on = transfer_conf_on?("rshell_enabled")
    Log.info("Transfer: remote shell is #{on ? 'on' : 'off'} (#{transfer_conf_path})")
    on
  end

  # The file the switches are read from: RECEIVE_CONF, else RECEIVE_CONF_SYS
  # (the system's copy, both off).
  def transfer_conf_path
    File.exist?(RECEIVE_CONF) ? RECEIVE_CONF : RECEIVE_CONF_SYS
  end

  # key = true among the top-level keys of transfer_conf_path. The rules of
  # FmrbReceiveConf (/usr/share/transfer/receive_conf.rb, which the apps and
  # the shell read it with) on the one line the kernel needs, read here
  # because this is a Spinel program: before the first table, the key, its
  # value up to a comment. No line, another value or no file: off.
  def transfer_conf_on?(key)
    path = transfer_conf_path
    return false unless File.exist?(path)
    text = nil
    begin
      f = File.open(path, "r")
      text = f.read
      f.close
    rescue => e
      Log.warn("Transfer: cannot read #{path}: #{e.message}")
      return false
    end
    return false if text.nil?
    on = false
    lines = text.split("\n")
    i = 0
    while i < lines.size
      line = lines[i].strip
      i += 1
      break if line.start_with?("[")       # top-level keys only
      next unless line.start_with?(key)
      idx = line.index("=")
      next unless idx
      k = line[0, idx].to_s.strip
      next unless k == key
      v = line[idx + 1, line.length - idx - 1].to_s
      hash_idx = v.index("#")
      v = v[0, hash_idx].to_s if hash_idx
      on = v.strip == "true"
    end
    on
  end

  # ---- the window menu (doc/window_menu) ----

  # Reload <app>? on the desktop, for an app started from a file (the
  # title bar's right click asked this before the window menu; now the
  # menu's Reload does).
  def ask_reload(pid)
    info = _get_app_info(pid)
    return nil unless info && info[:load_mode] == 1 && info[:path]
    return nil unless @desktop_pid
    app_name = info[:name] || "App"
    fwd = {
      "cmd" => "confirm_dialog",
      "message" => "Reload #{app_name}?",
      "on_yes_cmd" => "reload",
      "reload_pid" => pid,
      "reload_path" => info[:path]
    }
    _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(fwd))
    nil
  end

  # The app at pid asked for its window menu at (x, y) of its window. The
  # desktop gets what it needs to draw it: where on the screen, the app's
  # name, whether it can be reloaded (started from a file), whether it can
  # be sent (movable, its own word) and how sending stands:
  #   send 0  off (send_enabled is not true in receive.toml)
  #   send 1  on, but the transfer app is not on the network yet (why)
  #   send 2  on and connected: the transfer app sends its list of the
  #           machines on the network to the desktop at once (peers_to)
  # A message carries 176 bytes, so the name and the reason are cut.
  def open_window_menu(pid, data)
    return nil unless @desktop_pid
    return nil if pid == @desktop_pid
    info = _get_app_info(pid)
    return nil unless info
    update_window_list(false)
    win = find_window_by_pid(pid)
    return nil unless win
    x = win[:x] + (data["x"] || 0).to_i
    y = win[:y] + (data["y"] || 0).to_i
    reload = info[:load_mode] == 1 && info[:path] ? true : false
    movable = data["movable"] ? true : false
    snd = 0
    why = ""
    if movable && transfer_conf_on?("send_enabled")
      if @xfer_ready && @xfer_pid >= 0
        snd = 2
      else
        snd = 1
        # On, but not running (it ended, or the switch was written by hand):
        # started here, the menu says it is connecting.
        start_transfer
        why = @xfer_reason
      end
    end
    fwd = { "cmd" => "window_menu", "pid" => pid, "name" => clip((info[:name] || "App").to_s, 40),
            "x" => x, "y" => y, "movable" => movable, "reload" => reload, "send" => snd,
            "why" => clip(why, 60) }
    _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(fwd))
    if snd == 2
      req = { "cmd" => "peers_to", "pid" => @desktop_pid, "for" => pid }
      _send_raw_message(@xfer_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(req))
    end
    nil
  end

  def move_stage(stage, ms)
    @mv_stage = stage
    @mv_until = Machine.board_millis + ms
    nil
  end

  def move_ask_calls
    move_stage(MV_CALLS, MV_CALLS_MS)
    req = MessagePack.pack({ "cmd" => "checkpoint_calls" })
    _send_raw_message(@mv_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    nil
  end

  def note_transfer_ready(pid, node)
    adopt_transfer(pid) if @xfer_pid < 0
    return nil if pid != @xfer_pid
    @xfer_ready = true
    @xfer_reason = ""
    Log.info("Transfer app connected as #{node}")
    move_ask_calls if @mv_pid >= 0 && @mv_stage == MV_TRANSFER
    nil
  end

  # The remote shell's session opened or ended (doc/remote_shell): the
  # desktop shows its mark on the menu bar while one is open.
  def note_rshell_state(pid, on)
    adopt_transfer(pid) if @xfer_pid < 0
    return nil if pid != @xfer_pid
    tell_rshell_state(on)
    nil
  end

  def tell_rshell_state(on)
    @rshell_open = on
    Log.info("Remote shell session #{on ? 'open' : 'closed'}")
    return nil unless @desktop_pid
    fwd = { "cmd" => "rshell_state", "on" => on }
    _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(fwd))
    nil
  end

  def note_transfer_down(pid, reason)
    return nil if pid != @xfer_pid
    @xfer_ready = false
    @xfer_reason = reason
    Log.warn("Transfer app not connected: #{reason}")
    nil
  end

  # The app's list is written: the transfer app asks the destination.
  def note_checkpoint_calls(pid, path)
    return nil if pid != @mv_pid || @mv_stage != MV_CALLS
    move_stage(MV_CHECK, MV_CHECK_MS)
    req = MessagePack.pack({ "cmd" => "move_check", "to" => @mv_to, "calls" => path })
    _send_raw_message(@xfer_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    nil
  end

  # The destination's answer, before anything is stopped. missing: the names
  # its build lacks that the app does not require (one space between them):
  # a warning, the app is moved all the same.
  def note_move_checked(pid, ok, reason, missing)
    return nil if pid != @xfer_pid || @mv_stage != MV_CHECK
    unless ok
      move_over(false, reason, -1, "")
      return nil
    end
    unless missing.empty?
      Log.warn("Move: #{@mv_to} lacks methods PID #{@mv_pid} calls: #{missing} (it is moved all the same)")
    end
    move_stage(MV_WRITE, MV_WRITE_MS)
    start_checkpoint(@mv_pid, false, -1, @mv_hold)
    nil
  end

  # Written and held: the transfer app carries the image there. The hold is
  # the limit from here on (tick_checkpoint_hold lets it go on).
  def move_send(path)
    move_stage(MV_SEND, @mv_hold + 2000)
    req = MessagePack.pack({ "cmd" => "move_send", "to" => @mv_to, "path" => path })
    _send_raw_message(@xfer_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    nil
  end

  # The hold ran out while the image was on its way: the transfer app gives
  # it up (the destination drops what it holds) unless it is committed there
  # already; a copy that comes up after all is stopped (note_move_sent).
  def move_stop_send
    return nil if @xfer_pid < 0
    req = MessagePack.pack({ "cmd" => "move_stop", "to" => @mv_to })
    _send_raw_message(@xfer_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    nil
  end

  # The image is up there (there: its PID there) or was not taken.
  def note_move_sent(pid, ok, there, reason, missing)
    return nil if pid != @xfer_pid
    if @mv_stage != MV_SEND
      # Too late: the app went on here, so the copy there is stopped.
      if ok && !@mv_late_to.empty?
        Log.warn("Move: up on #{@mv_late_to} as PID #{there} after the app went on here; stopping it there")
        req = MessagePack.pack({ "cmd" => "move_cancel", "to" => @mv_late_to, "pid" => there })
        _send_raw_message(@xfer_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
        @mv_late_to = ""
      end
      return nil
    end
    if ok
      detail = "moved to #{@mv_to} as PID #{there}"
      detail = "#{detail}; it lacks: #{missing}" unless missing.empty?
      tell_held_app(true, clip(detail, 120))
      move_over(true, detail, there, missing)
    else
      tell_held_app(false, clip("not taken there: #{reason}", 120))
      move_over(false, "not taken there: #{reason}", -1, "")
    end
    nil
  end

  # A step ran out of time.
  def tick_move
    return nil if @mv_pid < 0 || @mv_stage == MV_NONE
    return nil if Machine.board_millis < @mv_until
    st = @mv_stage
    if st == MV_TRANSFER
      why = @xfer_reason.empty? ? "it did not connect" : @xfer_reason
      move_over(false, "no Asterism connection in #{MV_TRANSFER_MS} ms (#{why})", -1, "")
    elsif st == MV_CALLS
      move_over(false, "the app did not list the methods it calls", -1, "")
    elsif st == MV_CHECK
      move_over(false, "the transfer app did not answer about #{@mv_to}", -1, "")
    elsif st == MV_WRITE
      # Should it still be held later, the hold lets it go on.
      move_over(false, "the app was not written in #{MV_WRITE_MS} ms", -1, "")
    elsif st == MV_SEND
      # The hold ran out first and the app went on (note_checkpoint_continued
      # is how a move in this step normally ends without an answer).
      @mv_late_to = @mv_to
      move_stop_send
      move_over(false, "no answer from #{@mv_to}", -1, "")
    end
    nil
  end

  # The moving app or the transfer app has ended.
  def note_move_exit(pid)
    if pid == @xfer_pid
      @xfer_pid = -1
      @xfer_ready = false
      @xfer_reason = "the transfer app ended"
      tell_rshell_state(false) if @rshell_open
      st = @mv_stage
      if @mv_pid >= 0 && st != MV_NONE && st != MV_WRITE && st != MV_SEND
        move_over(false, "the transfer app ended", -1, "")
      end
    end
    if pid == @mv_pid && @mv_stage != MV_SEND
      move_over(false, "the app ended", -1, "")
    end
    nil
  end

  # The move is over: the asker hears it (an app: "checkpoint_result"; a tool
  # reads the app's answer in C, which a move given up before the app was
  # stopped writes through "checkpoint_untaken").
  def move_over(ok, what, there, missing)
    return nil if @mv_pid < 0
    took = Machine.board_millis - @mv_t0
    if ok
      Log.info("Move: PID #{@mv_pid} #{what} (#{took} ms)")
    else
      Log.warn("Move: PID #{@mv_pid} not moved to #{@mv_to}: #{what} (#{took} ms)")
    end
    st = @mv_stage
    if !ok && st != MV_SEND && st != MV_WRITE
      req = MessagePack.pack({ "cmd" => "checkpoint_untaken", "reason" => clip(what, 130) })
      _send_raw_message(@mv_pid, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    end
    reply_move(ok, what, there, missing)
    @mv_pid = -1
    @mv_to = ""
    @mv_reply = -1
    @mv_hold = 0
    @mv_stage = MV_NONE
    @mv_until = 0
    nil
  end

  def reply_move(ok, what, there, missing)
    to = @mv_reply
    return nil if to < 0
    # An app that moved itself has closed: nobody to tell.
    return nil if ok && to == @mv_pid
    reply = if ok
              { "cmd" => "checkpoint_result", "pid" => @mv_pid, "ok" => true, "to" => @mv_to,
                "there" => there, "missing" => clip(missing, 100 - @mv_to.size) }
            else
              { "cmd" => "checkpoint_result", "pid" => @mv_pid, "ok" => false, "to" => @mv_to,
                "reason" => clip(what, 110 - @mv_to.size) }
            end
    _send_raw_message(to, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(reply))
    nil
  end

  # s cut to at most n bytes: a message to an app carries 176 bytes in all
  # (FMRB_MAX_MSG_PAYLOAD_SIZE), and a longer one is not sent.
  def clip(s, n)
    return s if s.bytesize <= n
    s.byteslice(0, n).to_s
  end

  # A move refused before it began (another under way, no such app).
  def tell_untaken(target, reply_to, to, why)
    Log.warn("Move: PID #{target} not moved to #{to}: #{why}")
    if _get_app_info(target)
      req = MessagePack.pack({ "cmd" => "checkpoint_untaken", "reason" => clip(why, 130) })
      _send_raw_message(target, FmrbConst::MSG_TYPE_APP_CONTROL, req)
    end
    return nil if reply_to < 0
    reply = { "cmd" => "checkpoint_result", "pid" => target, "ok" => false, "to" => clip(to, 64),
              "reason" => clip(why, 110 - clip(to, 64).size) }
    _send_raw_message(reply_to, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(reply))
    nil
  end

  # A power entry the user confirmed (the desktop's confirm dialog sends it
  # here, as it sends "reboot"): done in the desktop's VM, which has
  # FmrbSystem.power (doc/linux_native L6).
  def forward_power(pid, data)
    action = data["action"].to_s
    Log.info("Power #{action} requested by PID #{pid}; forwarding to desktop")
    return nil unless @desktop_pid
    fwd = { "cmd" => "do_power", "action" => action }
    _send_raw_message(@desktop_pid, FmrbConst::MSG_TYPE_APP_CONTROL, MessagePack.pack(fwd))
    nil
  end

  def main_loop
    Log.info("main_loop started")
    while true
      tick_process
      drain_messages(message_wait_ms)
    end
  end

  # Poll-based message drain (control inversion): block up to budget_ms for the
  # first message, then drain any queued burst non-blocking (bounded). Replaces
  # the C _spin, so the mruby and Spinel kernels share this loop. Each dispatch
  # is guarded so one bad message logs and continues instead of killing the VM
  # (the old _spin caught per-message exceptions in C).
  def drain_messages(budget_ms)
    msg = _poll_message(budget_ms)
    return unless msg
    dispatch_message(msg)
    n = 0
    while n < MSG_DRAIN_BURST
      m = _poll_message(0)
      break unless m
      dispatch_message(m)
      n += 1
    end
  end

  def dispatch_message(msg)
    begin
      msg_handler(msg)
      tell_app_focus
      tick_park_wait
    rescue => e
      Log.error("Error in msg_handler: #{e.class}: #{e.message}")
    end
  end

  def sync_files
    files = _get_sync_files
    if files.empty?
      Log.info("No files to sync")
      return
    end
    Log.info("File sync: #{files.size} file(s) configured")
    files.each_with_index do |entry, i|
      result = _sync_file(entry[:src], entry[:dest])
      if result
        Log.info("File sync [#{i}]: #{entry[:src]} synced")
      else
        Log.warn("File sync [#{i}]: #{entry[:src]} failed or not found")
      end
    end
    Log.info("File sync complete")
  end

  # The clock itself is set in C during boot (main/kernel/fmrb_rtc.c), so all
  # that is left here is telling the graphics side what time it is.
  #
  # It used to read the RTC through picoruby's I2C and RX8900 / RX8130 classes,
  # which the Spinel build has no way to resolve, so the whole block sat behind
  # a spinel-strip marker on the assumption that the platform check above always
  # returns first. On the device it does not: PLATFORM is "esp32", the check
  # passes, and what followed had been stripped -- so the Spinel kernel silently
  # left the clock at the epoch. Reading it in C removes the engine from the
  # question entirely.
  def sync_rtc
    unless FmrbConst::PLATFORM == "esp32"
      Log.info("RTC sync: skipped (not ESP32)")
      return
    end
    _sync_time_to_host
    Log.info("RTC sync: time sent to host")
  end

  def initial_sequence
    # Check protocol version with host (retry up to 3 times for startup timing)
    version_ok = false
    attempt = 0
    while attempt < 3
      Log.info("Checking Protocol version... (attempt #{attempt + 1}/3)")
      if check_protocol_version(5000)
        version_ok = true
        break
      end
      Log.warn("Protocol version check attempt #{attempt + 1} failed, retrying...")
      Machine.delay_ms(500)
      attempt += 1
    end
    unless version_ok
      Log.error("ERROR: Protocol version check failed after 3 attempts")
      _set_error_led(FmrbConst::LED_ERR_VERSION_MISMATCH)
      raise "Protocol version check failed"
    end
    Log.info("Protocol version check passed")

    # Check GA firmware version (retry up to 3 times)
    ga_ok = false
    attempt = 0
    while attempt < 3
      Log.info("Checking GA version... (attempt #{attempt + 1}/3)")
      if check_ga_version(5000)
        ga_ok = true
        break
      end
      Log.warn("GA version check attempt #{attempt + 1} failed, retrying...")
      Machine.delay_ms(500)
      attempt += 1
    end
    unless ga_ok
      Log.error("ERROR: GA version check failed after 3 attempts")
      _set_error_led(FmrbConst::LED_ERR_VERSION_MISMATCH)
      raise "GA version check failed"
    end
    Log.info("GA version check passed")

    # Sync files to host (after protocol version confirmed)
    sync_files

    # Sync RTC to system clock (ESP32 only)
    sync_rtc

    setup = _boot_mode == BOOT_MODE_SETUP
    if setup
      # The setup mode (doc/ruby_asterism/report/cf3.md): the board waits for
      # its connection settings over BLE. No app and no services: there is no
      # WiFi to use, and the internal RAM goes to BLE.
      Log.info("Setup mode: no app started; waiting for settings over BLE")
      _show_setup
      # Nothing more to start: the board now waits for the user.
      FmrbKernel.boot_complete!
    elsif _boot_mode == BOOT_MODE_APP
      # One app and nothing else: no desktop, no launcher.
      @boot_app_mode = true
      start_single_app
    else
      # Spawn system desktop app (bg canvas z=0, fg canvas z=254)
      desktop_pid = _spawn_app_req("system/desktop")
      if desktop_pid
        @desktop_pid = desktop_pid
        _set_hid_target(desktop_pid)
        @hid_target_pid = desktop_pid
      else
        Log.error("Failed to spawn system desktop app")
      end
    end

    spawn_service_host unless setup
    spawn_transfer_if_receiving unless setup
    nil
  end

  # Note that this app is to run full screen even though its own .app.toml
  # does not ask for it, and act on it in on_app_started.
  #
  # Not here: at this point the task exists but is still INIT, and
  # fmrb_app_set_fullscreen refuses a context that is not running yet -- the
  # request was accepted, silently did nothing, and the app came up in the
  # window its toml describes. Once the app has its canvas it is the ordinary
  # runtime switch (the same one F11 uses), which resizes the canvas it
  # already made.
  #
  # A list rather than one slot: two apps can be starting at once (a service
  # list with two entries), and a single slot loses the first.
  def remember_spawn_fullscreen(pid)
    info = _get_app_info(pid)
    if info && info[:headless]
      Log.warn("Spawn fullscreen ignored: pid=#{pid} is headless")
      return nil
    end
    @spawn_fullscreen_pids << pid unless @spawn_fullscreen_pids.index(pid)
    nil
  end

  # The user-service host (doc/user_extension/services/plan.md): one VM for
  # every resident service the machine has been asked to run. It is started
  # only when there is a list to read -- a machine with neither file behaves
  # exactly as it did before this existed, and pays nothing.
  #
  # After the desktop, not before: an entry may ask for an app to be started
  # at boot, and that app needs a desktop to come back to.
  def spawn_service_host
    # Modern only (plan.md, 対象機種). Retro is the machine with 6% of its
    # flash left, and its firmware does not carry the host or the samples at
    # all -- this gate is what makes the Retro simulator, which shares this
    # kernel and can see the files in the working tree, behave like the
    # machine it stands in for. One gate: turning services on for Retro later
    # is this line plus the build lists.
    return nil unless FmrbConst::HW_FAMILY == "modern"
    sys_list = File.exist?(SERVICES_SYS_TOML)
    usr_list = File.exist?(SERVICES_USR_TOML)
    return nil unless sys_list || usr_list
    svc_pid = _spawn_app_req("default/services")
    if svc_pid
      @service_host_pid = svc_pid
      Log.info("Service host started (pid=#{svc_pid})")
    else
      Log.error("Failed to spawn the service host")
    end
    nil
  end

  # ---- Single-app boot (system_conf boot_mode = "app") ----
  #
  # A machine that exists to run one thing (doc/headless_s3/plan.md): the
  # kernel starts startup_app full screen instead of the desktop, and when it
  # dies -- an exception, not a stop it asked for -- starts it again, up to
  # startup_app_retries times. After that it gives up: the reason goes to the
  # log and to the screen, and the machine stays there until reset. Any
  # machine can be set this way; nothing here is board specific.
  BOOT_MODE_APP = 1
  BOOT_MODE_SETUP = 2
  SINGLE_APP_RESPAWN_DELAY_MS = 1000

  def start_single_app
    @single_app_path = _startup_app
    @single_app_retries = _startup_app_retries
    if @single_app_path.empty?
      give_up_single_app("boot_mode is \"app\" but startup_app is empty.")
      return nil
    end
    Log.info("Single-app boot: #{@single_app_path} (retries=#{@single_app_retries})")
    spawn_single_app
    nil
  end

  def spawn_single_app
    pid = _spawn_app_req(@single_app_path)
    unless pid
      reason = spawn_error_reason
      Log.error("Single-app boot: cannot start #{@single_app_path}: #{reason}")
      @single_app_error = reason
      note_single_app_failure
      return nil
    end
    @single_app_pid = pid
    @single_app_error = ""
    remember_spawn_fullscreen(pid)
    after_spawn(pid)
    # The app is up, so the boot is over: this boot has no desktop to say it
    # (the desktop does when its boot animation ends). Respawns repeat it
    # harmlessly; a boot whose app never starts stays in the boot pattern.
    FmrbKernel.boot_complete!
    nil
  end

  # Called from cleanup_terminated_app for every app that ends.
  def note_single_app_death(pid, expected)
    return nil if @single_app_pid == 0
    return nil unless pid == @single_app_pid
    @single_app_pid = 0
    if expected
      Log.info("Single-app boot: #{@single_app_path} stopped on request; not restarting")
      return nil
    end
    note_single_app_failure
    nil
  end

  def note_single_app_failure
    @single_app_deaths += 1
    if @single_app_deaths > @single_app_retries
      give_up_single_app("#{@single_app_path} failed #{@single_app_deaths} times. #{@single_app_error}")
      return nil
    end
    total = @single_app_retries + 1
    Log.warn("Single-app boot: #{@single_app_path} died (#{@single_app_deaths}/#{total}); starting it again in #{SINGLE_APP_RESPAWN_DELAY_MS} ms")
    @single_app_respawn_at = Machine.board_millis + SINGLE_APP_RESPAWN_DELAY_MS
    nil
  end

  # Called from the tick. 0 means nothing pending.
  def tick_single_app_respawn
    at = @single_app_respawn_at
    return nil if at == 0
    return nil if Machine.board_millis < at
    @single_app_respawn_at = 0
    spawn_single_app
    nil
  end

  def give_up_single_app(reason)
    @single_app_respawn_at = 0
    Log.error("Single-app boot: giving up. #{reason}")
    _show_halt("STOPPED\n\n#{halt_reason(reason)}\n\nReset to try again.")
    nil
  end

  # Below this width the halt screen keeps only the first line of the reason:
  # on a 128-pixel screen the backtrace would push the last line, the one that
  # says what to do next, off the bottom. The serial log has the whole text.
  HALT_FULL_REASON_MIN_WIDTH = 320

  def halt_reason(reason)
    return reason if _display_width >= HALT_FULL_REASON_MIN_WIDTH
    nl = reason.index("\n")
    nl ? reason[0, nl] : reason
  end

  # Called from cleanup_terminated_app for every app that ends. In the
  # single-app boot, an app other than startup_app -- in practice one started
  # with the development /app/launch -- that dies without being asked to is
  # not started again (a development loop wants it stopped, not repeated),
  # but the screen says which app it was and why, the way the give-up screen
  # does: without a desktop there is nowhere else to show it. The next app to
  # come up takes the screen down (on_app_started).
  def note_launched_app_death(pid, label, expected)
    return nil unless @boot_app_mode
    return nil if expected
    return nil if pid == @single_app_pid || pid == @service_host_pid
    reason = @last_error_pid == pid ? @last_error_text : ""
    reason = "(no error message)" if reason.empty?
    @last_error_pid = -1
    @last_error_text = ""
    Log.error("Single-app boot: #{label} died: #{reason}")
    _show_halt("STOPPED\n\n#{label}\n#{halt_reason(reason)}\n\nLaunch an app to go on.")
    nil
  end

  # The halt screen comes down when an app is up again (on_app_started).
  def clear_halt_for(pid)
    return nil unless @boot_app_mode
    Log.info("Single-app boot: halt screen cleared for pid=#{pid}") if _clear_halt
    nil
  end

  def start
    initial_sequence
    main_loop
  end
end

# Start the kernel
Log.info "Family mruby OS Kernel starting..."

begin
  kernel = FmrbKernelImpl.new
  Log.info "Kernel created successfully"
  kernel.start
rescue => e
  Log.error "Exception caught: #{e.class}"
  Log.error "Message: #{e.message}"
  Log.error "Backtrace:"
  Log.error e.backtrace.join("\n") if e.backtrace
end

Log.info "Family mruby OS Kernel exit"
