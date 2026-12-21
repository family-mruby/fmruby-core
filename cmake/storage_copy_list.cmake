# storage_copy_list.cmake - copy into the staged storage tree the files of
# flash/ that may be distributed: the ones git tracks, and the ones rake setup
# generates there from tracked sources (the editor's help, Asterism's message
# types and Transfer). The list is made on the host by rake build:esp32
# (rakelib/build.rake, storage_file_list), because the build container has no
# git; one path per line, relative to flash/.
#
#   cmake -DSRC=<flash/> -DDST=<staged tree> -DLIST=<list file>
#         -P storage_copy_list.cmake
#
# Whatever else lies in flash/ (the simulator's /home, apps the store put in
# /app/usr, flash/cache, flash/data, ...) is the checkout's own and stays out
# of every image (doc/headless_s3/report/ms3.md). Without a list (a tree that
# is not a git checkout, or an idf.py run without rake) the whole of flash/ is
# copied, as before, with a warning.

foreach(var SRC DST LIST)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "storage_copy_list.cmake: -D${var}= is required")
    endif()
endforeach()

if(NOT EXISTS ${LIST})
    message(WARNING "storage_copy_list.cmake: no ${LIST} (rake build:esp32 makes it from "
                    "git); copying the whole of ${SRC}, files outside git included")
    file(COPY ${SRC}/ DESTINATION ${DST})
    return()
endif()

file(STRINGS ${LIST} files ENCODING UTF-8)
set(copied 0)
foreach(f IN LISTS files)
    if(f STREQUAL "")
        continue()
    endif()
    if(f MATCHES "^/" OR f MATCHES "(^|/)\\.\\.(/|$)")
        message(FATAL_ERROR "${LIST}: '${f}' must be a path inside ${SRC}")
    endif()
    if(NOT EXISTS ${SRC}/${f})
        # Listed by git but deleted in the working tree: not there to copy.
        continue()
    endif()
    get_filename_component(dir "${f}" DIRECTORY)
    file(COPY ${SRC}/${f} DESTINATION ${DST}/${dir})
    math(EXPR copied "${copied} + 1")
endforeach()
file(MAKE_DIRECTORY ${DST})
message(STATUS "storage: ${copied} files of ${SRC} (the ones git tracks and rake setup makes)")
