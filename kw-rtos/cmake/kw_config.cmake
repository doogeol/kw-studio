# Configuration: the option table include/kw/kw_config.h, read by scripts/kwconf.py.
# 설정 옵션 표는 include/kw/kw_config.h에 있으며 scripts/kwconf.py가 읽는다.
set(KW_OPTION_TABLE ${KW_ROOT}/include/kw/kw_config.h)
set(KW_CONF ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwconf.py)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             ${KW_OPTION_TABLE} ${KW_ROOT}/include/kw/cpu_kind.h ${KW_ROOT}/scripts/kwconf.py)

# One empty cache entry per option, so that "cmake -LH" lists them and -DKW_CFG_X=v works.
# 옵션마다 빈 캐시 항목을 하나 둬서 "cmake -LH"에 나오고 -DKW_CFG_X=v가 동작하게 한다.
macro(kw_declare_options)
  execute_process(COMMAND ${KW_CONF} vars --header ${KW_OPTION_TABLE} -o ${CMAKE_BINARY_DIR}/kw_options.cmake
                  RESULT_VARIABLE kw_rc ERROR_VARIABLE kw_err)
  if(kw_rc)
    message(FATAL_ERROR "${kw_err}")
  endif()
  include(${CMAKE_BINARY_DIR}/kw_options.cmake)       # the cache entries, KW_OPTION_NAMES
                                                      # 캐시 항목과 KW_OPTION_NAMES
endmacro()

# Every image or set for ONE core writes PIN ${KW_PINS_ONE_CORE}: the SoC chooses a lock for several cores, and
# an option that names a core may name another one than 0. An option that names a core belongs in this list.
# 단일 코어용 이미지와 설정에 모두 PIN ${KW_PINS_ONE_CORE}를 쓴다. SoC는 여러 코어용 락을 고르고 코어를 지정하는 옵션에는 0 이외의
# 값이 올 수 있다. 코어를 지정하는 옵션은 이 목록에 넣는다.
set(KW_PINS_ONE_CORE  KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_UP KW_CFG_TICK_CORE=0
                      KW_CFG_IRQ_CORE=0)
# Pins of every set of the host tree.
# 호스트 트리의 모든 설정에서 고정할 값
set(KW_HOST_PINS)
if(KW_ARCH STREQUAL "sim")
  set(KW_HOST_PINS KW_CFG_SIM_BUS=1)
endif()

# kw_config_resolve(<set> DIR <dir> FACTS <file> FLAGS <flag>... [CONFIG <N=V>...] [PIN <N=V>...])
# Writes <dir>/kw_autoconf.h and <dir>/kw_autoconf.cmake. Layers, lowest first: header default, SoC (base first),
# board (base first), image, -DKW_CFG_X=v, -D<set>_KW_CFG_X=v, pins (of the host tree, then of the image).
# kw_config_resolve(<set> DIR <dir> FACTS <file> FLAGS <flag>... [CONFIG <N=V>...] [PIN <N=V>...])는 <dir>/kw_autoconf.h와
# <dir>/kw_autoconf.cmake를 쓴다. 우선순위가 낮은 쪽부터 헤더 기본값, SoC(기반부터), 보드(기반부터), 이미지, -DKW_CFG_X=v,
# -D<set>_KW_CFG_X=v, 고정값(호스트 트리, 이미지 순)이다.
function(kw_config_resolve set)
  cmake_parse_arguments(A "" "DIR;FACTS" "FLAGS;CONFIG;PIN" ${ARGN})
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
  # <origin>|<variable> 형식으로 우선순위가 낮은 것부터 둔다. origin은 값이 적힌 파일을 가리킨다.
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
                    "pin host in cmake/kw_config.cmake|KW_HOST_PINS" "pin ${set} in ${file}|A_PIN")
  set(layers)
  foreach(layer ${table})
    string(REGEX MATCH "^(.*)[|](.*)$" layer "${layer}")
    if(${CMAKE_MATCH_2})
      list(JOIN ${CMAKE_MATCH_2} "," values)
      list(APPEND layers --layer "${CMAKE_MATCH_1}:${values}")
    endif()
  endforeach()
  foreach(use ${KW_CHAIN_USES})                      # the files taken from the chains (cmake/kw_chain.cmake)
                                                     # 체인에서 가져온 파일(cmake/kw_chain.cmake)
    list(APPEND layers --uses "${use}")
  endforeach()
  # The identity of the build, for an image that compares itself with the header of another one. Not in the host tree: a
  # test that needs it brings its own numbers.
  # 다른 이미지의 헤더와 자신을 비교하는 이미지용 빌드 식별 정보다. 호스트 트리에서는 필요한 테스트가 자체 수치를 제공한다.
  if(NOT KW_ARCH STREQUAL "sim" AND NOT "${KW_BOARD_BOOT_CHIP_ID}" STREQUAL "" AND NOT "${KW_BOARD_BOOT_BOARD_ID}" STREQUAL "")
    foreach(row "SOC|chip|CHIP_ID" "BOARD|board|BOARD_ID" "SOC||CPU_ACCEPT")
      string(REGEX MATCH "^(.*)[|](.*)[|](.*)$" row "${row}")
      set(kind ${CMAKE_MATCH_1})
      set(key "${CMAKE_MATCH_2}")
      set(name KW_BOARD_BOOT_${CMAKE_MATCH_3})
      if("${${name}}" STREQUAL "")
        continue()
      endif()
      kw_chain_origin(${kind} ${name} file)
      get_filename_component(chain ${file} DIRECTORY)
      get_filename_component(chain ${chain} NAME)
      string(TOLOWER ${kind} word)
      list(JOIN ${name} "," values)
      if(key)
        list(APPEND layers --boot-id "${word} ${chain} in ${file}:${key}=${values}")
      else()
        list(APPEND layers --cpu-accept "${word} ${chain} in ${file}:${values}")
      endif()
    endforeach()
  endif()
  list(JOIN A_FLAGS "\n" flags)
  file(WRITE ${A_DIR}/probe_flags.txt "${flags}\n")
  execute_process(
    COMMAND ${KW_CONF} resolve --header ${KW_OPTION_TABLE} --set ${set} --cpu-kind ${KW_CPU}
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
# kw_get_config(<set> <KW_CFG_option> <out-var>)는 결정된 값을 가져온다. enum 옵션이면 심볼이다.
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
# -DKW_CFG_X나 -D<image>_KW_CFG_X의 오타를 무시하면 안 된다. 모든 설정을 만든 뒤 호출한다.
function(kw_check_option_names)
  get_cmake_property(vars CACHE_VARIABLES)
  get_property(sets GLOBAL PROPERTY KW_SETS)
  set(unknown)
  foreach(var ${vars})
    if("$CACHE{${var}}" STREQUAL "")                  # not set; also an entry of an option that is gone
                                                      # 설정되지 않았거나 없어진 옵션의 항목
      continue()
    endif()
    if(var MATCHES "^(([A-Za-z0-9_]+)_)?(KW_CFG_[A-Za-z0-9_]*)$")
      set(prefix "${CMAKE_MATCH_2}")
      set(option "${CMAKE_MATCH_3}")
      set(value "${${var}}")                         # read by its name: else CMake calls it "not used by the project"
                                                     # 이름으로 읽는다. 그러지 않으면 CMake가 "not used by the project"로
                                                     # 표시한다.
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
