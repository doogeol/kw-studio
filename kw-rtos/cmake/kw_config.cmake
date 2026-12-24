# Configuration: the option table include/kw/kw_config.h, read by scripts/kwconf.py.
set(KW_OPTION_TABLE ${KW_ROOT}/include/kw/kw_config.h)
set(KW_CONF ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwconf.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${KW_OPTION_TABLE} ${KW_ROOT}/include/kw/cpu_kind.h ${KW_ROOT}/scripts/kwconf.py)

# One empty cache entry per option, so that "cmake -LH" lists them and -DKW_CFG_X=v works.
macro(kw_declare_options)
  execute_process(COMMAND ${KW_CONF} vars --header ${KW_OPTION_TABLE} -o ${CMAKE_BINARY_DIR}/kw_options.cmake
                  RESULT_VARIABLE kw_rc ERROR_VARIABLE kw_err)
  if(kw_rc)
    message(FATAL_ERROR "${kw_err}")
  endif()
  include(${CMAKE_BINARY_DIR}/kw_options.cmake)       # the cache entries, KW_OPTION_NAMES
endmacro()

# Every image or set for ONE core writes PIN ${KW_PINS_ONE_CORE}: the SoC chooses a lock for several cores, and
# an option that names a core may name another one than 0. An option that names a core belongs in this list, one
# that a boot image cannot honour in the pins of its kind.
set(KW_PINS_ONE_CORE  KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0)
set(KW_KIND_PINS_bl0  ${KW_PINS_ONE_CORE} KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=2048)
set(KW_KIND_PINS_bl1  ${KW_KIND_PINS_bl0})
set(KW_KIND_PINS_firmware)
set(KW_KIND_PINS_host KW_CFG_SIM_BUS=1)

# kw_config_resolve(<set> KIND <kind> DIR <dir> FACTS <file> FLAGS <flag>... [CONFIG <N=V>...] [PIN <N=V>...])
# Writes <dir>/kw_autoconf.h and <dir>/kw_autoconf.cmake. Layers, lowest first: header default, SoC (base first),
# board (base first), image, -DKW_CFG_X=v, -D<set>_KW_CFG_X=v, pins (of the kind, then of the image).
function(kw_config_resolve set)
  cmake_parse_arguments(A "" "KIND;DIR;FACTS" "FLAGS;CONFIG;PIN" ${ARGN})
  set(cache)
  set(image_cache)
  foreach(name ${KW_OPTION_NAMES})
    if(NOT "$CACHE{${name}}" STREQUAL "")
      list(APPEND cache "${name}=$CACHE{${name}}")
    endif()
    if(NOT "$CACHE{${set}_${name}}" STREQUAL "")
      list(APPEND image_cache "${name}=$CACHE{${set}_${name}}")
    endif()
  endforeach()
  # <origin>|<variable>, lowest first; the origin names the file where the value is written
  set(table)
  foreach(kind SOC BOARD)
    string(TOLOWER ${kind} word)
    foreach(name ${KW_${kind}_CHAIN})
      kw_find_dir(${word} ${name} file "")
      kw_short_path(${file}/${word}.cmake file)
      list(APPEND table "${word} ${name} in ${file}|KW_${kind}_CONFIG_${name}")
    endforeach()
  endforeach()
  kw_short_path(${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt file)
  list(APPEND table "image ${set} in ${file}|A_CONFIG" "cache|cache" "image-cache|image_cache"
                    "pin ${A_KIND} in cmake/kw_config.cmake|KW_KIND_PINS_${A_KIND}" "pin ${set} in ${file}|A_PIN")
  set(layers)
  foreach(layer ${table})
    string(REGEX MATCH "^(.*)[|](.*)$" layer "${layer}")
    if(${CMAKE_MATCH_2})
      list(JOIN ${CMAKE_MATCH_2} "," values)
      list(APPEND layers --layer "${CMAKE_MATCH_1}:${values}")
    endif()
  endforeach()
  foreach(use ${KW_CHAIN_USES})                      # the files taken from the chains (cmake/kw_chain.cmake)
    list(APPEND layers --uses "${use}")
  endforeach()
  list(JOIN A_FLAGS "\n" flags)
  file(WRITE ${A_DIR}/probe_flags.txt "${flags}\n")
  execute_process(
    COMMAND ${KW_CONF} resolve --header ${KW_OPTION_TABLE} --set ${set} --kind ${A_KIND} --cpu-kind ${KW_CPU}
            --facts ${A_FACTS} ${layers} -o ${A_DIR}/kw_autoconf.h --cmake ${A_DIR}/kw_autoconf.cmake
            --cc ${CMAKE_C_COMPILER} --cflags-file ${A_DIR}/probe_flags.txt
    RESULT_VARIABLE rc OUTPUT_VARIABLE notices ERROR_VARIABLE err OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(rc)
    message(FATAL_ERROR "${set}: ${err}")
  endif()
  if(notices)
    message(NOTICE "${notices}")
  endif()
endfunction()

# kw_get_config(<set> <KW_CFG_option> <out-var>): the resolved value; the symbol for an enum option.
function(kw_get_config set option out)
  get_property(dir GLOBAL PROPERTY KW_SET_${set}_DIR)
  if(NOT dir)
    message(FATAL_ERROR "kw_get_config: no set '${set}'")
  endif()
  include(${dir}/kw_autoconf.cmake)
  string(REGEX REPLACE "^KW_CFG_" "" name "${option}")
  if(NOT DEFINED CFG_${name})
    message(FATAL_ERROR "kw_get_config: no option '${option}'")
  endif()
  set(${out} "${CFG_${name}}" PARENT_SCOPE)
endfunction()

# A misspelt -DKW_CFG_X or -D<image>_KW_CFG_X must not be ignored. Called when every set exists.
function(kw_check_option_names)
  get_cmake_property(vars CACHE_VARIABLES)
  get_property(sets GLOBAL PROPERTY KW_SETS)
  set(unknown)
  foreach(var ${vars})
    if("$CACHE{${var}}" STREQUAL "")                  # not set; also an entry of an option that is gone
      continue()
    endif()
    if(var MATCHES "^(([A-Za-z0-9_]+)_)?(KW_CFG_[A-Za-z0-9_]*)$")
      set(prefix "${CMAKE_MATCH_2}")
      set(option "${CMAKE_MATCH_3}")
      if(NOT option IN_LIST KW_OPTION_NAMES)
        list(APPEND unknown ${option})
      elseif(prefix AND NOT prefix IN_LIST sets)
        message(FATAL_ERROR "-D${var}: this build tree has no image or set '${prefix}'. It has: ${sets}")
      endif()
    endif()
  endforeach()
  if(unknown)
    execute_process(COMMAND ${KW_CONF} check --header ${KW_OPTION_TABLE} ${unknown} ERROR_VARIABLE err)
    message(FATAL_ERROR "On the command line or in the cache: ${err}Remove it with cmake -U<name>.")
  endif()
endfunction()
