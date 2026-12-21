# storage_keep_only.cmake - leave in a staged storage tree only what a
# board's allowlist names (config/storage_include_common.txt and
# config/boards/<board>/storage_include.txt; the top-level CMakeLists.txt
# runs this for a board that has the latter, the Mini boards).
#
#   cmake -DROOT=<staged tree> "-DLIST=<file>;<file>" -DETC_GEN=<dir>
#         -P storage_keep_only.cmake
#
# LIST: the allowlist files. One path per line, relative to the storage
# root, # starts a comment.
# A file stays when it is a listed path or lies under one; a listed
# directory stays even when it is empty. The files the build generates for
# /etc (ETC_GEN: system_conf.toml and the rest, rake build:esp32) always
# stay, whatever the list says. Everything else goes, flash_local/ included:
# a file added to flash/ later reaches the board only once it is listed.
# A listed path that is not in the tree is named in a warning (a typo, or a
# generated directory this checkout has not made yet).

foreach(var ROOT LIST ETC_GEN)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "storage_keep_only.cmake: -D${var}= is required")
    endif()
endforeach()

set(keep "")
foreach(list_file IN LISTS LIST)
    file(STRINGS ${list_file} lines)
    foreach(line IN LISTS lines)
        string(REGEX REPLACE "#.*$" "" line "${line}")
        string(STRIP "${line}" line)
        if(line STREQUAL "")
            continue()
        endif()
        if(line MATCHES "^/" OR line MATCHES "(^|/)\\.\\.(/|$)")
            message(FATAL_ERROR "${list_file}: '${line}' must be a path inside the storage root")
        endif()
        string(REGEX REPLACE "/+$" "" line "${line}")
        list(APPEND keep "${line}")
        if(NOT EXISTS ${ROOT}/${line})
            message(WARNING "${list_file}: '${line}' is not in the staged tree")
        endif()
    endforeach()
endforeach()

# The generated /etc files, by name.
file(GLOB etc_gen RELATIVE ${ETC_GEN} ${ETC_GEN}/*)
foreach(name IN LISTS etc_gen)
    list(APPEND keep "etc/${name}")
endforeach()

# Files: removed unless kept.
file(GLOB_RECURSE files RELATIVE ${ROOT} LIST_DIRECTORIES false ${ROOT}/*)
set(removed 0)
foreach(f IN LISTS files)
    set(hit FALSE)
    foreach(k IN LISTS keep)
        string(LENGTH "${k}/" klen)
        string(SUBSTRING "${f}" 0 ${klen} head)
        if(f STREQUAL k OR head STREQUAL "${k}/")
            set(hit TRUE)
            break()
        endif()
    endforeach()
    if(NOT hit)
        file(REMOVE ${ROOT}/${f})
        math(EXPR removed "${removed} + 1")
    endif()
endforeach()

# Directories left empty, deepest first, unless listed (or above a listed
# path).
file(GLOB_RECURSE dirs RELATIVE ${ROOT} LIST_DIRECTORIES true ${ROOT}/*)
list(SORT dirs ORDER DESCENDING)
foreach(d IN LISTS dirs)
    if(NOT IS_DIRECTORY ${ROOT}/${d})
        continue()
    endif()
    set(hit FALSE)
    foreach(k IN LISTS keep)
        string(LENGTH "${d}/" dlen)
        string(SUBSTRING "${k}" 0 ${dlen} head)
        if(d STREQUAL k OR head STREQUAL "${d}/")
            set(hit TRUE)
            break()
        endif()
    endforeach()
    if(hit)
        continue()
    endif()
    file(GLOB entries ${ROOT}/${d}/*)
    if(entries STREQUAL "")
        file(REMOVE_RECURSE ${ROOT}/${d})
    endif()
endforeach()

file(GLOB_RECURSE left RELATIVE ${ROOT} LIST_DIRECTORIES false ${ROOT}/*)
list(LENGTH left nleft)
message(STATUS "storage_keep_only: ${nleft} files kept, ${removed} left out")
