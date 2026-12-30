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

set(EDGE_LINK_OPTS
  -sASYNCIFY=1
  -sMODULARIZE=1
  -sEXPORT_NAME=createFmrbEdge
  -sENVIRONMENT=node
  -sALLOW_MEMORY_GROWTH
  -sSTACK_SIZE=65536
  # Its cookie at the low end of a stack is where the port looks for an
  # overflow, and where the kernel measures what was never used.
  -sSTACK_OVERFLOW_CHECK=0
  -sEXIT_RUNTIME=0)

function(edge_poc name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE freertos_hosted)
  target_link_options(${name} PRIVATE ${EDGE_LINK_OPTS} -sASSERTIONS=1 --profiling-funcs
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
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/audio_backend_none.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/libc_shim_edge.c
  ${CMAKE_CURRENT_SOURCE_DIR}/backend/stats_edge.c)
target_include_directories(core_objs PRIVATE ${WASM_BACKEND}
  ${MRBGEMS}/mruby-checkpoint/include)
# FMRB_PLATFORM_WASM: the shared sources take the browser build's branches.
target_compile_definitions(core_objs PRIVATE
  FMRB_PLATFORM_WASM=1 FMRB_PLATFORM_EDGE=1 FMRB_HAVE_CHECKPOINT)

# What the host calls and reads: the machine's clockwork, the picture, the
# input ring and the clipboard, launches and stops by path.
set(EDGE_EXPORTS
  main malloc free
  fmrb_edge_pump fmrb_edge_next_ms fmrb_edge_switches fmrb_edge_pauses
  fmrb_edge_heap_used fmrb_edge_print_stacks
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

add_executable(core $<TARGET_OBJECTS:core_objs>)
target_link_libraries(core PRIVATE freertos_hosted lgfx_hosted ${FMRB_HOSTED_LIBMRUBY})
# Real files through NODERAWFS, taken from the working directory.
target_link_options(core PRIVATE ${EDGE_LINK_OPTS}
  -sNODERAWFS=1
  -sINITIAL_MEMORY=67108864
  -sMAXIMUM_MEMORY=104857600
  -sASSERTIONS=1
  --profiling-funcs
  "-sEXPORTED_FUNCTIONS=${EDGE_EXPORTS}"
  "-sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,HEAP32")
