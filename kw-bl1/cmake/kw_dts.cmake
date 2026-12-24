# The devicetree of a board, turned into C while the project is configured (the list of driver sources depends on it).
#
#   kw_dts(<out> <gen-dir> [OVERLAYS <file>...] [BINDINGS <folder>...])
#
# takes the chain that kw_chain(<out> ...) left, runs the C preprocessor over board.dts (and the overlays behind it) and then
# scripts/kwdtgen.py, which writes devicetree_facts.h, devicetree_generated.h, .c and .cmake into <gen-dir>. It sets <out>_DT_<X>
# in the caller's scope for each KW_DT_<X> of devicetree_generated.cmake: CLASS_SOURCES, DRIVER_SOURCES (paths from the project
# folder), INPUTS, and facts. OVERLAYS are devicetree files that change the board for a test; BINDINGS are folders beside
# dts/bindings. <gen-dir>/commands.txt holds the two command lines.
#
# A change of a file that was read, of a binding or of the generator configures the build again. So does a new or removed header
# or devicetree file in a directory of the chain: it may take the place of the one a base has. <gen-dir>/levels.txt lists these
# files. The compiler's record of the headers it read cannot know a header that was not there, so everything that is compiled
# with the include path of the chain has to depend on <out>_DT_LEVELS, the path of this list.
# An error of the devicetree stops the configuration with the line of the generator.
#
# Needs KW_PYTHON (command of the Python interpreter) and an enabled language C.

function(_kw_dts_run file)                      # runs the command in ARGN, appends it to <file>, stops at an error
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE text ERROR_VARIABLE text)
  list(JOIN ARGN " " line)
  file(APPEND "${file}" "${line}\n")
  if(NOT status EQUAL 0)
    message(FATAL_ERROR "the devicetree cannot be used\n${text}")
  endif()
endfunction()

function(kw_dts out gen)
  cmake_parse_arguments(PARSE_ARGV 2 A "" "" "OVERLAYS;BINDINGS")
  set(root "${KW_CHAIN_ROOT}")
  file(MAKE_DIRECTORY "${gen}")
  file(WRITE "${gen}/commands.txt" "")
  set(wrapper "#include <board.dts>\n")
  foreach(overlay IN LISTS A_OVERLAYS)
    string(APPEND wrapper "#include \"${overlay}\"\n")
  endforeach()
  file(WRITE "${gen}/tree.pp.in" "${wrapper}")
  set(includes ${${out}_INCLUDES} "${root}/dts/common")
  list(TRANSFORM includes PREPEND "-I")
  _kw_dts_run("${gen}/commands.txt" ${CMAKE_C_COMPILER} -E -x assembler-with-cpp -undef -nostdinc ${includes}
    "${gen}/tree.pp.in" -o "${gen}/tree.pp")
  set(bindings "${root}/dts/bindings" ${A_BINDINGS})
  set(flags "")
  foreach(folder IN LISTS bindings)
    list(APPEND flags -b "${folder}")
  endforeach()
  _kw_dts_run("${gen}/commands.txt" ${KW_PYTHON} "${root}/scripts/kwdtgen.py" --root "${root}" --in "${gen}/tree.pp" ${flags}
    --cpu "${${out}_CPU}" --out "${gen}")
  include("${gen}/devicetree_generated.cmake")
  set(inputs "${root}/scripts/kwdtgen.py" "${root}/include/kw/kw_config.h" ${${out}_FILES})
  foreach(file IN LISTS KW_DT_INPUTS)
    get_filename_component(file "${file}" ABSOLUTE BASE_DIR "${root}")
    list(APPEND inputs "${file}")
  endforeach()
  foreach(folder IN LISTS bindings)
    file(GLOB_RECURSE found CONFIGURE_DEPENDS "${folder}/*.json")
    list(APPEND inputs ${found})
  endforeach()
  set(levels "")
  foreach(file IN LISTS ${out}_FILES)
    get_filename_component(level "${file}" DIRECTORY)
    file(GLOB_RECURSE found CONFIGURE_DEPENDS "${level}/*.h" "${level}/*.dts" "${level}/*.dtsi")
    list(APPEND levels ${found})
  endforeach()
  list(JOIN levels "\n" levels)
  set(before "")
  if(EXISTS "${gen}/levels.txt")
    file(READ "${gen}/levels.txt" before)
  endif()
  if(NOT EXISTS "${gen}/levels.txt" OR NOT before STREQUAL "${levels}\n")        # its time says when the list changed
    file(WRITE "${gen}/levels.txt" "${levels}\n")
  endif()
  set(${out}_DT_LEVELS "${gen}/levels.txt" PARENT_SCOPE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs})
  foreach(x CLASS_SOURCES DRIVER_SOURCES INPUTS BOOT_STREAM VECTOR_RELAY)
    set(${out}_DT_${x} "${KW_DT_${x}}" PARENT_SCOPE)
  endforeach()
endfunction()
