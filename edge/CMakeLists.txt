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

# Thread-local variables. Without threads __thread is one plain global, which
# every task would share. All of them go into one section instead, which the
# port saves and restores at every switch (port_fiber.c). The section's name
# is a C identifier, so that the linker defines __start_/__stop_ for it.
# lib/upstream/family_mruby_edge.rb has the same defines for libmruby.
add_compile_definitions(
  "__thread=__attribute__((section(\"fmrb_tls\")))"
  "_Thread_local=__attribute__((section(\"fmrb_tls\")))")

set(FMRB_HOSTED_PLATFORM edge)
set(FMRB_HOSTED_MRUBY_BUILD family-mruby-edge)
set(FMRB_HOSTED_NATIVE_ISA OFF)
set(FMRB_HOSTED_PTR32 ON)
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
