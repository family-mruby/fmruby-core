# Compile Ruby files to C bytecode files
# This script provides CMake functions to compile Ruby files to C bytecode
#
# Supports subdirectory concatenation:
#   If a .app.rb file has a matching subdirectory (e.g., system_desktop/ for
#   system_desktop.app.rb), all .rb files in that subdirectory are prepended
#   to the main file before compilation. This allows splitting large scripts
#   into modules while keeping single-file picorbc compilation.
#   FMRB_MIXIN_EXCLUDE_<base> / FMRB_MIXIN_EXTRA_<base> (set by the caller)
#   take parts out of that list and add stand-ins for them, for a part one
#   family of machines leaves out.
#
# Supports parts from elsewhere in the tree:
#   The first "# combine: a.rb b/c.rb" line of the file names files (relative to the file's directory) that go in front of the
#   subdirectory's files, in the order written. For a part another program
#   or the storage shares (the transfer app takes FmrbReceiveConf from
#   flash/usr/share/transfer/). rakelib/hosted.rake reads the same line.
#
# An app (*.app.rb) gets autostart.rb after it: the call that starts the
# FmrbApp subclass it defines (app files do not end with MyApp.new.start).

# Step 1: Prepare Ruby bytecode source files (call before idf_component_register)
# Arguments:
#   RUBY_FILES_VAR - Variable name containing list of Ruby files
#   OUTPUT_DIR - Directory where C files will be generated
#   COMPONENT_SRCS_VAR - Variable name to append generated C files to
function(prepare_ruby_bytecode_sources RUBY_FILES_VAR OUTPUT_DIR COMPONENT_SRCS_VAR)
  # Get the list of Ruby files from the variable
  set(RUBY_FILES ${${RUBY_FILES_VAR}})

  foreach(RB_FILE ${RUBY_FILES})
    get_filename_component(RB_NAME ${RB_FILE} NAME_WE)
    set(C_FILE ${OUTPUT_DIR}/${RB_NAME}.c)

    # Add to component sources
    list(APPEND ${COMPONENT_SRCS_VAR} ${C_FILE})
  endforeach()

  # Update the parent scope variable
  set(${COMPONENT_SRCS_VAR} ${${COMPONENT_SRCS_VAR}} PARENT_SCOPE)
endfunction()

# Step 2: Generate Ruby bytecode compilation commands (call after idf_component_register)
# Arguments:
#   RUBY_FILES_VAR - Variable name containing list of Ruby files
#   OUTPUT_DIR - Directory where C files will be generated
function(generate_ruby_bytecode_commands RUBY_FILES_VAR OUTPUT_DIR)
  # Upstream renamed the prism-based compiler binary picorbc -> mrbc
  # (mruby-bin-mrbc). Same -B<sym> -o<out> <in> CLI. Since picoruby
  # 39c6c132984c (mruby's build system, 3f1f7716) a cross build makes its mrbc
  # in a build of its own, build/mrbc/default (named for the MRB_INT32 /
  # MRB_NO_FLOAT it carries: none here), and bin/mrbc is no longer made.
  set(PICORBC ${CMAKE_CURRENT_LIST_DIR}/../components/picoruby-esp32/picoruby/build/mrbc/default/bin/mrbc)

  # Get the list of Ruby files from the variable
  set(RUBY_FILES ${${RUBY_FILES_VAR}})

  foreach(RB_FILE ${RUBY_FILES})
    get_filename_component(RB_NAME ${RB_FILE} NAME_WE)
    set(C_FILE ${OUTPUT_DIR}/${RB_NAME}.c)

    # Check for matching subdirectory (e.g., system_desktop/ for system_desktop.app.rb)
    # Strip .app suffix to get base name: "system_desktop.app" -> "system_desktop"
    string(REPLACE ".app" "" RB_BASE ${RB_NAME})
    get_filename_component(RB_DIR ${RB_FILE} DIRECTORY)
    set(SUBDIR ${RB_DIR}/${RB_BASE})

    set(SUB_RB_FILES "")
    if(IS_DIRECTORY ${SUBDIR})
      # CONFIGURE_DEPENDS: a part added to (or taken from) the directory is
      # seen by the next build, not only after the next full configure.
      # Without it, the build concatenates the old list of parts.
      file(GLOB SUB_RB_FILES CONFIGURE_DEPENDS ${SUBDIR}/*.rb)
      list(SORT SUB_RB_FILES)  # Deterministic order
      # A part this build leaves out, and what stands in for it (after the
      # subdirectory's own files, still before the main file): set by the
      # caller as FMRB_MIXIN_EXCLUDE_<base> / FMRB_MIXIN_EXTRA_<base>.
      if(FMRB_MIXIN_EXCLUDE_${RB_BASE})
        list(REMOVE_ITEM SUB_RB_FILES ${FMRB_MIXIN_EXCLUDE_${RB_BASE}})
      endif()
      if(FMRB_MIXIN_EXTRA_${RB_BASE})
        list(APPEND SUB_RB_FILES ${FMRB_MIXIN_EXTRA_${RB_BASE}})
      endif()
    endif()
    # "# combine:" parts, in front of everything else
    set(COMBINE_RB_FILES "")
    file(STRINGS ${RB_FILE} COMBINE_LINE LIMIT_COUNT 80 REGEX "^# combine:")
    if(COMBINE_LINE)
      list(GET COMBINE_LINE 0 COMBINE_LINE)
      string(REGEX REPLACE "^# combine:[ \t]*" "" COMBINE_LINE "${COMBINE_LINE}")
      separate_arguments(COMBINE_NAMES UNIX_COMMAND "${COMBINE_LINE}")
      foreach(CN ${COMBINE_NAMES})
        get_filename_component(CP ${CN} ABSOLUTE BASE_DIR ${RB_DIR})
        if(NOT EXISTS ${CP})
          message(FATAL_ERROR "${RB_FILE}: its \"# combine:\" part ${CP} is missing "
                              "(a part rake setup copies from the asterism checkout? run rake setup)")
        endif()
        list(APPEND COMBINE_RB_FILES ${CP})
      endforeach()
      list(PREPEND SUB_RB_FILES ${COMBINE_RB_FILES})
    endif()
    set(TAIL_RB_FILES "")
    if(RB_FILE MATCHES "\\.app\\.rb$")
      set(TAIL_RB_FILES ${CMAKE_CURRENT_LIST_DIR}/ruby/autostart.rb)
    endif()

    if(SUB_RB_FILES OR TAIL_RB_FILES)
      # Concatenate sub/*.rb + main.rb (+ autostart.rb for an app)

      set(COMBINED_FILE ${OUTPUT_DIR}/${RB_NAME}_combined.rb)
      set(COMBINED_MAP ${OUTPUT_DIR}/${RB_NAME}_combined.map.json)

      # Concatenate sub/*.rb + main.rb AND emit a line map (combined line ->
      # original file:line) for the remote debugger. Byte-identical to the old
      # `cat`, plus the .map.json side output (see tools/debug/gen_combined_rb.py).
      add_custom_command(
        OUTPUT ${COMBINED_FILE} ${COMBINED_MAP}
        COMMAND ${CMAKE_COMMAND} -E echo "Concatenating ${SUBDIR}/*.rb + ${RB_FILE} (+ line map)..."
        COMMAND python3 ${CMAKE_CURRENT_LIST_DIR}/../tools/debug/gen_combined_rb.py
                ${COMBINED_FILE} ${COMBINED_MAP} ${SUB_RB_FILES} ${RB_FILE} ${TAIL_RB_FILES}
        DEPENDS ${SUB_RB_FILES} ${RB_FILE} ${TAIL_RB_FILES}
                ${CMAKE_CURRENT_LIST_DIR}/../tools/debug/gen_combined_rb.py
        COMMENT "Concatenating subdirectory files for ${RB_NAME}"
        VERBATIM
      )

      # Compile concatenated file
      add_custom_command(
        OUTPUT ${C_FILE}
        COMMAND ${CMAKE_COMMAND} -E echo "Compiling ${COMBINED_FILE}..."
        COMMAND ${CMAKE_COMMAND} -E make_directory ${OUTPUT_DIR}
        COMMAND ${PICORBC} -g -B${RB_NAME}_irep -o${C_FILE} ${COMBINED_FILE}
        DEPENDS ${COMBINED_FILE}
        COMMENT "Compiling ${RB_NAME} (with subdirectory modules) to bytecode"
        VERBATIM
      )
    else()
      # No subdirectory - compile directly
      add_custom_command(
        OUTPUT ${C_FILE}
        COMMAND ${CMAKE_COMMAND} -E echo "Compiling ${RB_FILE}..."
        COMMAND ${CMAKE_COMMAND} -E make_directory ${OUTPUT_DIR}
        COMMAND ${PICORBC} -g -B${RB_NAME}_irep -o${C_FILE} ${RB_FILE}
        DEPENDS ${RB_FILE}
        COMMENT "Compiling ${RB_FILE} to bytecode"
        VERBATIM
      )
    endif()
  endforeach()
endfunction()
