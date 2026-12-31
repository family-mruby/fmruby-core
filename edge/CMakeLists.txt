# Standalone build for the edge target: Family mruby as WebAssembly without
# threads, for hosts that allow none (a Cloudflare Durable Object;
# doc/cloudflare/plan.md). Everything runs on one thread, the tasks as
# Emscripten fibers (hosted/port/port_fiber.c), and the machine advances when
# JavaScript calls fmrb_edge_pump() (edge/tools/host.js does it on Node.js).
#
# Configure it through emcmake (rakelib/edge.rake). The firmware's source list
# is hosted/hosted.cmake, shared with the browser build (wasm/) and the native
# program (native/); the objects of this build cannot be mixed with the
# browser build's, which are compiled with -pthread.

cmake_minimum_required(VERSION 3.16)
project(fmruby_edge C CXX)

if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "edge/ must be configured with emcmake (see rake edge:poc)")
endif()

set(CMAKE_C_STANDARD 11)

# No path of the PC that builds it in __FILE__ (wasm/CMakeLists.txt).
get_filename_component(FMRB_SRC_PARENT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_compile_options("-ffile-prefix-map=${FMRB_SRC_PARENT}=.")

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# For measuring (doc/cloudflare/report/e1.md): the optimization level of the
# firmware's own sources and of the link, a link as it would be published (no
# checks, no function names), Asyncify off (which gives a size and does not
# run) and Asyncify kept away from code that never waits.
set(EDGE_OPT "-O2" CACHE STRING "-O2, -O3, -Os or -Oz")
option(EDGE_SHIP "no runtime checks and no function names" OFF)
option(EDGE_ASYNCIFY "OFF: the size without Asyncify; the result does not run" ON)
option(EDGE_ASYNCIFY_NARROW "leave out of Asyncify what never waits" OFF)
set(CMAKE_C_FLAGS_RELEASE "${EDGE_OPT} -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "${EDGE_OPT} -DNDEBUG")
set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${EDGE_OPT}")

# A __thread variable goes into a section that the port saves and restores at
# a switch; libmruby is built with the same (lib/upstream/family_mruby_edge.rb).
add_compile_options("SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/../hosted/port/port_fiber_tls.h")

set(FMRB_HOSTED_PLATFORM edge)
set(FMRB_HOSTED_MRUBY_BUILD family-mruby-edge)
set(FMRB_HOSTED_NATIVE_ISA OFF)
set(FMRB_HOSTED_PTR32 ON)
# No wasm apps (doc/cloudflare/plan.md 5).
set(FMRB_HOSTED_WAMR OFF)
include(${CMAKE_CURRENT_SOURCE_DIR}/../hosted/hosted.cmake)

# ------------------------------------------------------------------- PoC
#
#   poc             wasm/poc/poc_main.c, the browser port's test, unchanged
#   poc_stop_clock  the same for a clock that stands still during a pump
#   fiber_poc       what only this port has (edge/poc/fiber_poc.c)

if(EDGE_ASYNCIFY)
  set(EDGE_LINK_OPTS -sASYNCIFY=1)
else()
  set(EDGE_LINK_OPTS -sERROR_ON_UNDEFINED_SYMBOLS=0)
endif()
list(APPEND EDGE_LINK_OPTS
  -sMODULARIZE=1
  -sEXPORT_NAME=createFmrbEdge
  -sALLOW_MEMORY_GROWTH
  -sSTACK_SIZE=65536
  # Its cookie at the low end of a stack is where the port looks for an
  # overflow, and where the kernel measures what was never used.
  -sSTACK_OVERFLOW_CHECK=0
  -sEXIT_RUNTIME=0)

function(edge_poc name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE freertos_hosted)
  target_link_options(${name} PRIVATE ${EDGE_LINK_OPTS} -sENVIRONMENT=node
    -sASSERTIONS=1 --profiling-funcs
    -sINITIAL_MEMORY=33554432 -sMAXIMUM_MEMORY=104857600)
endfunction()

edge_poc(poc ${CMAKE_CURRENT_SOURCE_DIR}/../wasm/poc/poc_main.c)
edge_poc(poc_stop_clock ${CMAKE_CURRENT_SOURCE_DIR}/../wasm/poc/poc_main.c)
target_compile_definitions(poc_stop_clock PRIVATE POC_CLOCK_STOPS)
edge_poc(fiber_poc ${CMAKE_CURRENT_SOURCE_DIR}/poc/fiber_poc.c)

# ------------------------------------------------------------------ core
#
# The firmware: hosted/hosted.cmake's shared set, the browser build's
# backends where they fit, and edge/backend/ for the rest.

set(WASM_BACKEND ${CMAKE_CURRENT_SOURCE_DIR}/../wasm/backend)
fmrb_hosted_core_objs(core_objs)
target_sources(core_objs PRIVATE
  ${WASM_BACKEND}/main_wasm.c
  ${WASM_BACKEND}/page_settings_wasm.c
  ${WASM_BACKEND}/display_backend_wasm.cpp
  ${WASM_BACKEND}/input_wasm.c
  ${WASM_BACKEND}/clip_wasm.c
  ${WASM_BACKEND}/launch_wasm.c
  ${WASM_BACKEND}/storage_wasm.c
  ${WASM_BACKEND}/libc_shim_wasm.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/audio_backend_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/files_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/guests_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/libc_shim_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/long_sleep_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/stats_edge.c)
target_include_directories(core_objs PRIVATE ${WASM_BACKEND}
  ${MRBGEMS}/mruby-checkpoint/include)
# FMRB_PLATFORM_WASM: the shared sources take the browser build's branches.
target_compile_definitions(core_objs PRIVATE
  FMRB_PLATFORM_WASM=1 FMRB_PLATFORM_EDGE=1 FMRB_HAVE_CHECKPOINT)

# When sound is rendered, without a change to the shared sources
# (edge/backend/audio_backend_edge.c): the clock of the APU task, and what the
# commands call.
set(AUDIO_P4 ${CMAKE_CURRENT_SOURCE_DIR}/../main/drivers/audio_p4)
set_property(SOURCE ${AUDIO_P4}/audio_p4_task.c APPEND PROPERTY COMPILE_DEFINITIONS
  fmrb_hal_time_get_us=fmrb_edge_audio_time_us)
set(AUDIO_COMMANDS audio_p4_out_set=fmrb_edge_audio_out_set
  audio_p4_main_volume_set=fmrb_edge_audio_main_volume_set)
foreach(name nsf_play nsf_status stop_all hold_main fmsq_play_slot note_on note_off play_wav stop_wav)
  list(APPEND AUDIO_COMMANDS audio_p4_engine_${name}=fmrb_edge_audio_${name})
endforeach()
set_property(SOURCE ${AUDIO_P4}/audio_p4_handler.c APPEND PROPERTY COMPILE_DEFINITIONS ${AUDIO_COMMANDS})

# What the host calls and reads: the machine's clockwork, the picture, the
# sound, the input ring and the clipboard, launches and stops by path.
set(EDGE_EXPORTS
  main malloc free
  fmrb_edge_pump fmrb_edge_next_ms fmrb_edge_resumed
  fmrb_edge_unpack fmrb_edge_file_size fmrb_edge_file_read fmrb_edge_file_list fmrb_edge_file_remove
  fmrb_edge_sleep_until fmrb_edge_sleep_awake
  fmrb_edge_audio_ring fmrb_edge_audio_ring_samples fmrb_edge_audio_written fmrb_edge_audio_heard
  fmrb_edge_booted fmrb_edge_guest_in fmrb_edge_guest_out fmrb_edge_guest_status fmrb_edge_guest_what
  fmrb_edge_guest_pid fmrb_edge_guest_gen fmrb_edge_guest_forget fmrb_edge_app_lives fmrb_edge_app_stopped fmrb_edge_any_user_app
  fmrb_edge_switches fmrb_edge_pauses fmrb_edge_ticks
  fmrb_edge_heap_used fmrb_edge_memory_top fmrb_edge_print_stacks
  fmrb_wasm_frame_seq fmrb_wasm_frame_rgba fmrb_wasm_frame_width fmrb_wasm_frame_height
  fmrb_wasm_input_ring fmrb_wasm_input_ring_events fmrb_wasm_input_wr_ptr
  fmrb_wasm_text_cursor
  fmrb_wasm_clip_out_buf fmrb_wasm_clip_out_len_ptr fmrb_wasm_clip_out_seq_ptr
  fmrb_wasm_clip_in_buf fmrb_wasm_clip_in_cap fmrb_wasm_clip_in_len_ptr fmrb_wasm_clip_in_seq_ptr
  fmrb_wasm_launch_path fmrb_wasm_launch_cap fmrb_wasm_launch_req_ptr fmrb_wasm_launch_done_ptr
  fmrb_wasm_launch_pid_ptr fmrb_wasm_launch_err_ptr
  fmrb_wasm_kill_pid_ptr fmrb_wasm_kill_req_ptr fmrb_wasm_kill_done_ptr fmrb_wasm_kill_ok_ptr)
list(TRANSFORM EDGE_EXPORTS PREPEND "_")
list(JOIN EDGE_EXPORTS "," EDGE_EXPORTS)

if(EDGE_SHIP)
  set(EDGE_CHECK_OPTS -sASSERTIONS=0)
else()
  # The checks include one that a function left out of Asyncify is never on
  # the stack at a switch.
  set(EDGE_CHECK_OPTS -sASSERTIONS=1 --profiling-funcs)
endif()

# asyncify_remove.txt: the compilers of Ruby, Lua and Python, big numbers and
# elliptic curves, the drawing library, the marking of the garbage collector.
# They only compute and allocate, and the allocator's locks are never found
# taken when tasks change only where one waits.
if(EDGE_ASYNCIFY AND EDGE_ASYNCIFY_NARROW)
  list(APPEND EDGE_CHECK_OPTS
    "-sASYNCIFY_REMOVE=@${CMAKE_CURRENT_SOURCE_DIR}/asyncify_remove.txt")
endif()

find_program(RUBY ruby REQUIRED)

# The same objects linked for two hosts:
#   core         Node.js (edge/tools/host.js): core.js, CommonJS
#   core_worker  a Cloudflare Worker (edge/worker/): worker/core.mjs, an ES module
# Each link is a build of its own for a saved image (edge/tools/stamp.rb). The
# Worker's has no runtime checks: with them core.mjs takes a Worker with
# nodejs_compat for an old Node.js and refuses to start.
#
# Files are in linear memory (WasmFS), so that a saved image has them
# (edge/backend/files_edge.c).
function(edge_core name js environment)
  add_executable(${name} $<TARGET_OBJECTS:core_objs>)
  target_link_libraries(${name} PRIVATE freertos_hosted lgfx_hosted ${FMRB_HOSTED_LIBMRUBY})
  target_link_options(${name} PRIVATE ${EDGE_LINK_OPTS}
    -sENVIRONMENT=${environment}
    -sWASMFS=1
    "SHELL:--post-js ${CMAKE_CURRENT_SOURCE_DIR}/host/asyncify_post.js"
    -sINITIAL_MEMORY=33554432
    -sMAXIMUM_MEMORY=104857600
    ${EDGE_CHECK_OPTS} ${ARGN}
    "-sEXPORTED_FUNCTIONS=${EDGE_EXPORTS}"
    "-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,HEAP32")
  get_filename_component(dir ${js} DIRECTORY)
  get_filename_component(base ${js} NAME_WE)
  get_filename_component(suffix ${js} EXT)
  file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${dir})
  set_target_properties(${name} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${dir}
    OUTPUT_NAME ${base}
    SUFFIX ${suffix}
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/asyncify_remove.txt;${CMAKE_CURRENT_SOURCE_DIR}/host/asyncify_post.js")
  add_custom_command(TARGET ${name} POST_BUILD VERBATIM
    COMMAND ${RUBY} ${CMAKE_CURRENT_SOURCE_DIR}/tools/stamp.rb ${base}.wasm ${base}${suffix}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/${dir})
endfunction()

edge_core(core core.js node)
edge_core(core_worker worker/core.mjs web -sASSERTIONS=0)
