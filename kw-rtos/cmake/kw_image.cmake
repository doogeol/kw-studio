# Object sets and images. An object set is one configuration: its devicetree step, its kw_autoconf.h and
# its own objects of every source. An image is one object set that is linked, measured and checked.
# 오브젝트 집합과 이미지다. 오브젝트 집합은 설정 하나로 자체 devicetree 단계, kw_autoconf.h, 소스별 오브젝트를 갖는다. 이미지는 한
# 집합을 링크하고 측정하고 검사한 것이다.
#
# Everything generated for a set is in <build>/images/<set>/ and has one producer.
# 집합별 생성물은 모두 <build>/images/<set>/에 두며 각각 한 곳에서만 만든다.

set(KW_C_FLAGS      -std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)
# -Werror=undef: for assembly -Werror does not make an error of -Wundef.
# -ffile-prefix-map: no directory of the build machine in an image; debug information names files as KW_PATH_NAMES does
# (cmake/kw_chain.cmake). The build id of an image covers the debug information, too.
# 어셈블리에서는 -Werror가 -Wundef를 오류로 바꾸지 않아 -Werror=undef를 쓴다. -ffile-prefix-map으로 이미지에 빌드 머신의
# 디렉터리를 남기지 않는다. 디버그 정보는 KW_PATH_NAMES에 따라 파일 이름을 표시한다(cmake/kw_chain.cmake). 이미지의 빌드 ID에는
# 디버그 정보도 반영된다.
set(KW_ALL_FLAGS    -g -fno-common -Werror=undef -Werror=date-time)
foreach(kw_entry ${KW_PATH_NAMES} ${CMAKE_BINARY_DIR}=build)
  list(APPEND KW_ALL_FLAGS -ffile-prefix-map=${kw_entry})
endforeach()
# GCC passes these on to the assembler from version 13 on; before, an assembly file kept the directory.
# GCC는 버전 13부터 이 옵션들을 어셈블러에 넘긴다. 그 전에는 어셈블리 파일에 디렉터리가 남았다.
set(KW_ASM_FLAGS)
if(KW_ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 13)
  foreach(kw_entry ${KW_PATH_NAMES} ${CMAKE_BINARY_DIR}=build)
    list(APPEND KW_ASM_FLAGS -Wa,--debug-prefix-map=${kw_entry})
  endforeach()
endif()
set(KW_TARGET_FLAGS -ffreestanding -ffunction-sections)
set(KW_LINK_FLAGS   -nostdlib -nostartfiles -Wl,--gc-sections -Wl,--sort-section=alignment
                    -Wl,--orphan-handling=error -Wl,--fatal-warnings)
# KW_BUDGETS: budgets.conf of the board and its bases, base first, then that of an application outside this tree. Every call
# of kwsize.py gets all of them.
# KW_BUDGETS에는 기반부터 보드까지의 budgets.conf와 그다음 외부 애플리케이션의 파일을 둔다. kwsize.py를 호출할 때마다 모두 넘긴다.
set(KW_BUDGETS)
foreach(kw_dir ${KW_BOARD_DIRS})
  file(GLOB kw_file CONFIGURE_DEPENDS ${kw_dir}/budgets.conf)
  list(PREPEND KW_BUDGETS ${kw_file})
endforeach()
if(NOT CMAKE_SOURCE_DIR STREQUAL KW_ROOT)
  file(GLOB kw_file CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/budgets.conf)
  list(APPEND KW_BUDGETS ${kw_file})
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_BUDGETS})
set(KW_SET_KEYWORDS COMPONENTS SOURCES CONFIG PIN DTS DT_OVERLAYS DT_MODULES DT_DEVICES LTO DATA_SECTIONS OPTIMIZE)

# kw_add_objects(<set> COMPONENTS <component>... [SOURCES <file>...]
#     [CONFIG <NAME=VALUE>...] [PIN <NAME=VALUE>...]
#     [DTS <full|none>] [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_DEVICES <all|early>]
#     [LTO <ON|OFF>] [DATA_SECTIONS <ON|OFF>] [OPTIMIZE <flag>])
# 오브젝트 집합을 추가하는 호출 형식은 kw_add_objects(<set> COMPONENTS <component>... [SOURCES <file>...] [CONFIG <NAME=VALUE>...]
# [PIN <NAME=VALUE>...] [DTS <full|none>] [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_DEVICES <all|early>] [LTO <ON|OFF>]
# [DATA_SECTIONS <ON|OFF>] [OPTIMIZE <flag>])이다.
#
# DT_DEVICES early: for an image that calls kw_dev_init(0) only. It has the console, the system timer, the watchdogs and what
# they need; the drivers of the other devices of the board are not linked. Default: all.
# DT_DEVICES early는 kw_dev_init(0)만 호출하는 이미지용이다. 콘솔, 시스템 타이머, watchdog과 이들이 필요로 하는 것만 넣고 다른
# 보드 장치의 드라이버는 링크하지 않는다. 기본값은 all이다.
#
# Defaults: DTS full and OPTIMIZE -Os in the tree of a board, DTS none and OPTIMIZE -O2 in the host tree; LTO OFF.
# 기본값은 보드 트리에서 DTS full과 OPTIMIZE -Os, 호스트 트리에서 DTS none과 OPTIMIZE -O2이며 LTO는 OFF다.
function(kw_add_objects set)
  cmake_parse_arguments(A "" "DTS;DT_DEVICES;LTO;DATA_SECTIONS;OPTIMIZE"
    "COMPONENTS;SOURCES;CONFIG;PIN;DT_OVERLAYS;DT_MODULES" ${ARGN})
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "${set}: unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  if(NOT set MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "'${set}': the name of a set or image is a C identifier (-D<name>_KW_CFG_X addresses it)")
  endif()
  set(default_DTS full)
  set(default_OPTIMIZE -Os)
  if(KW_ARCH STREQUAL "sim")
    set(default_DTS none)
    set(default_OPTIMIZE -O2)
  endif()
  set(default_LTO OFF)
  set(default_DATA_SECTIONS ON)
  foreach(key DTS OPTIMIZE LTO DATA_SECTIONS)
    if(NOT DEFINED A_${key})
      set(A_${key} ${default_${key}})
    endif()
  endforeach()
  set(dir ${CMAKE_BINARY_DIR}/images/${set})
  file(MAKE_DIRECTORY ${dir})
  # an argument that the DTS mode would ignore is an error
  # DTS 모드에서 무시될 인자는 오류다.
  if(A_DTS STREQUAL "none" AND (A_DT_OVERLAYS OR A_DT_MODULES OR A_DT_DEVICES))
    message(FATAL_ERROR "${set}: DT_OVERLAYS, DT_MODULES and DT_DEVICES need DTS full")
  endif()
  if(A_DT_DEVICES AND NOT A_DT_DEVICES MATCHES "^(all|early)$")
    message(FATAL_ERROR "${set}: DT_DEVICES is all or early, not '${A_DT_DEVICES}'")
  endif()

  # 1. devicetree: sets KW_DT_* here, writes ${dir}/gen/devicetree_*
  # 1. devicetree에서 여기에 KW_DT_*를 설정하고 ${dir}/gen/devicetree_*를 쓴다.
  kw_chain_file(BOARD board.dts board_dts)
  if(NOT board_dts AND NOT A_DTS STREQUAL "none")
    message(FATAL_ERROR "${set}: no board.dts in ${KW_BOARD_DIRS}: the memory map of an image comes from the devicetree")
  endif()
  if(A_DTS STREQUAL "full")
    kw_dts_generate(${set} BOARD_DTS ${board_dts} OVERLAYS ${A_DT_OVERLAYS} MODULES ${A_DT_MODULES} DEVICES ${A_DT_DEVICES})
  elseif(A_DTS STREQUAL "none")
    kw_dts_generate(${set})
  else()
    message(FATAL_ERROR "${set}: DTS is full or none, not '${A_DTS}'")
  endif()
  if(KW_DT_PLACEHOLDER)
    kw_placeholder_warning()
  endif()

  # 2. configuration: every value of the set as CFG_<name>
  # 2. 설정의 각 값을 CFG_<name>으로 둔다.
  set(common ${KW_CPU_FLAGS} ${A_OPTIMIZE} ${KW_ALL_FLAGS})
  if(NOT KW_ARCH STREQUAL "sim")
    list(APPEND common ${KW_TARGET_FLAGS})
    if(A_DATA_SECTIONS)
      list(APPEND common -fdata-sections)
    endif()
  endif()
  if(A_LTO)
    list(APPEND common -flto)
  endif()
  list(APPEND common ${KW_USER_FLAGS})               # the words of CMAKE_C_FLAGS
                                                     # CMAKE_C_FLAGS를 구성하는 단어들
  # <root>/soc, <root>/boards: a derived header includes the one of its base as <base/kw_soc.h>
  # <root>/soc와 <root>/boards가 있어 파생 헤더가 기반 헤더를 <base/kw_soc.h>로 포함한다.
  set(roots)
  foreach(folder soc boards)
    foreach(root ${KW_ROOTS})
      list(APPEND roots ${root}/${folder})
    endforeach()
  endforeach()
  set(includes ${KW_ROOT}/include ${KW_ROOT}/arch/${KW_ARCH}/include ${KW_SOC_DIRS} ${KW_BOARD_DIRS} ${roots}
               ${dir} ${KW_DT_INCLUDE_DIRS})
  if(KW_ARCH STREQUAL "sim")                          # a test may hold drivers of its own
                                                      # 테스트에 자체 드라이버가 있을 수 있다.
    list(APPEND includes ${KW_ROOT}/arch/sim ${KW_ROOT}/tests/harness ${KW_ROOT}/tests/models)
  endif()
  list(TRANSFORM includes PREPEND -I OUTPUT_VARIABLE probe_includes)
  kw_config_resolve(${set} DIR ${dir} FACTS ${dir}/gen/devicetree_facts.h
                    FLAGS ${common} -std=c11 ${probe_includes} CONFIG ${A_CONFIG} PIN ${A_PIN})
  include(${dir}/kw_autoconf.cmake)
  # The reset code and kw_arch_start_secondaries() call the first component, which calls the second. The host tree starts
  # without them.
  # 리셋 코드와 kw_arch_start_secondaries()가 첫 컴포넌트를 호출하고 첫 컴포넌트가 두 번째를 호출한다. 호스트 트리는 둘 없이
  # 시작한다.
  if("arch" IN_LIST A_COMPONENTS AND CFG_BOOT AND NOT KW_ARCH STREQUAL "sim" AND
     NOT ("boot" IN_LIST A_COMPONENTS AND "crc" IN_LIST A_COMPONENTS))
    message(FATAL_ERROR "set ${set}: component arch with KW_CFG_BOOT=1 needs the components boot and crc")
  endif()

  # 3. sources
  # Storage code stops a request through lib/guard. The component comes by itself, so that no list of an image can forget it.
  # 3. 소스다. 저장 장치 코드는 lib/guard를 통해 요청을 차단한다. 이미지 목록에서 빠뜨릴 수 없도록 이 컴포넌트는 자동으로 넣는다.
  if(NOT "guard" IN_LIST A_COMPONENTS AND ("fs" IN_LIST A_COMPONENTS OR "storage" IN_LIST A_COMPONENTS OR
     (CFG_DRIVER_MODEL AND ("${KW_DT_CLASS_SOURCES}" MATCHES "(^|;)(flash|block|mmc|dma)/" OR KW_DT_SPI_FLASH_CS GREATER 0))))
    list(APPEND A_COMPONENTS guard)
  endif()
  set(normal)
  set(tp)
  foreach(file ${A_SOURCES})
    get_filename_component(file "${file}" ABSOLUTE)
    list(APPEND normal ${file})
  endforeach()
  get_property(known GLOBAL PROPERTY KW_COMPONENTS)
  foreach(c ${A_COMPONENTS})
    if(NOT c IN_LIST known)
      message(FATAL_ERROR "${set}: no component '${c}'. Declared: ${known}")
    endif()
    foreach(key SOURCES INCLUDES ENABLE THIRD_PARTY TARGET_ONLY OPTIONS)
      get_property(${key} GLOBAL PROPERTY KW_COMP_${c}_${key})
    endforeach()
    if(TARGET_ONLY AND KW_ARCH STREQUAL "sim")
      continue()
    endif()
    if(ENABLE)
      kw_config_value(${ENABLE} value)
      if(NOT value STREQUAL "1")
        continue()
      endif()
    endif()
    set(part normal)
    if(THIRD_PARTY)
      set(part tp)
    endif()
    foreach(item ${SOURCES})
      string(REGEX MATCH "^(.*)[|](.*)$" item "${item}")
      set(option "${CMAKE_MATCH_1}")
      set(file "${CMAKE_MATCH_2}")
      if(option)                                     # KW_CFG_X or KW_CFG_X=<value>
                                                     # KW_CFG_X 또는 KW_CFG_X=<value>
        set(want "")
        if(option MATCHES "^([^=]+)=(.*)$")
          set(option "${CMAKE_MATCH_1}")
          set(want "${CMAKE_MATCH_2}")
        endif()
        kw_config_value(${option} value)
        if(want STREQUAL "")
          if(NOT value MATCHES "^-?[0-9]+$")
            message(FATAL_ERROR "component '${c}': SOURCES_IF ${option}: an enum option needs the form ${option}=<symbol>")
          elseif(value STREQUAL "0")
            continue()
          endif()
        elseif(NOT value STREQUAL want)
          continue()
        endif()
      endif()
      if(file IN_LIST normal OR file IN_LIST tp)
        message(FATAL_ERROR "${set}: ${file} is compiled twice")
      endif()
      list(APPEND ${part} ${file})
      get_property(own_options GLOBAL PROPERTY KW_FILE_OPTIONS_${file})
      kw_integer_only(own_options ${file})
      if(OPTIONS OR own_options)
        set_property(SOURCE ${file} PROPERTY COMPILE_OPTIONS ${OPTIONS} ${own_options})
      endif()
    endforeach()
    list(APPEND includes ${INCLUDES})
  endforeach()
  if(EXISTS ${dir}/gen/devicetree_generated.c)
    list(APPEND normal ${dir}/gen/devicetree_generated.c)
  endif()
  # the RAM that the link leaves. A set without a devicetree is not linked, and a host test has a table of its own
  # 링크 뒤 남는 RAM이다. devicetree가 없는 집합은 링크하지 않고 호스트 테스트는 자체 테이블을 쓴다.
  if(CFG_SYS_HEAP AND NOT A_DTS STREQUAL "none" AND NOT KW_ARCH STREQUAL "sim")
    execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwheap.py pieces ${dir}/gen/devicetree_generated.json
                            -o ${dir}/kw_heap_pieces.c
                    RESULT_VARIABLE rc ERROR_VARIABLE err)
    if(rc)
      message(FATAL_ERROR "${set}: ${err}")
    endif()
    list(APPEND normal ${dir}/kw_heap_pieces.c)
  endif()
  if(NOT CFG_DRIVER_MODEL)                             # the board is described, but the image has no drivers
                                                       # 보드 설명은 있지만 이미지에 드라이버가 없다.
    set(KW_DT_DRIVER_SOURCES)
    set(KW_DT_CLASS_SOURCES)
  endif()
  set(drivers ${KW_DT_DRIVER_SOURCES})
  foreach(list drivers KW_DT_CLASS_SOURCES)            # absolute: the driver of a root outside the tree
                                                       # 절대 경로는 트리 밖 루트의 드라이버다.
    list(TRANSFORM ${list} PREPEND ${KW_ROOT}/drivers/ REGEX "^[^/]")
    list(APPEND normal ${${list}})
    foreach(file ${${list}})
      set(own_options)
      kw_integer_only(own_options ${file})
      if(own_options)
        set_property(SOURCE ${file} PROPERTY COMPILE_OPTIONS ${own_options})
      endif()
    endforeach()
  endforeach()
  if(CFG_IMAGE_INFO AND NOT KW_ARCH STREQUAL "sim")   # kw_build_info.h: which commit this is
                                                      # kw_build_info.h에 현재 커밋을 기록한다.
    list(APPEND includes ${CMAKE_BINARY_DIR}/gen/source)
    kw_source_id_target()
  endif()
  # Unix Makefiles does not see a forced include in assembly. Append: another set of this directory may
  # compile the same file.
  # Unix Makefiles는 어셈블리에서 강제로 포함한 파일을 인식하지 못한다. 이 디렉터리의 다른 집합도 같은 파일을 컴파일할 수 있어
  # 기존 목록에 추가한다.
  foreach(file ${normal})
    if(file MATCHES "\\.S$")
      set_property(SOURCE ${file} APPEND PROPERTY OBJECT_DEPENDS
                   ${dir}/kw_autoconf.h ${dir}/gen/devicetree_facts.h ${KW_OPTION_TABLE})
    endif()
  endforeach()

  # 4. objects
  # 4. 오브젝트
  list(APPEND common -include ${dir}/kw_autoconf.h)
  set(flags_normal ${common} "$<$<COMPILE_LANGUAGE:C>:${KW_C_FLAGS}>" "$<$<COMPILE_LANGUAGE:ASM>:${KW_ASM_FLAGS}>")
  set(flags_tp     ${common} -std=c99 -w)
  set(objects)
  set(targets)
  foreach(part normal tp)
    if(${part})
      add_library(${set}.${part} OBJECT ${${part}})
      target_include_directories(${set}.${part} PRIVATE ${includes})
      target_compile_options(${set}.${part} PRIVATE ${flags_${part}})
      if(CFG_IMAGE_INFO AND TARGET kw_source_id)
        add_dependencies(${set}.${part} kw_source_id)
      endif()
      list(APPEND targets ${set}.${part})
      list(APPEND objects $<TARGET_OBJECTS:${set}.${part}>)
    endif()
  endforeach()

  # 5. the handle
  # 5. 핸들
  set_property(GLOBAL APPEND PROPERTY KW_SETS ${set})
  set_property(GLOBAL PROPERTY KW_SET_${set}_DIR ${dir})
  set_property(GLOBAL PROPERTY KW_SET_${set}_OBJECTS "${objects}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_SOURCES "${normal}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_DRIVERS "${drivers}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_TARGETS "${targets}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_FLAGS "${common};${KW_C_FLAGS}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_INCLUDES "${includes}")
endfunction()

# The C sources of this tree compute with integers only, but on a CPU with an FPU a compiler may still park a value in one of its
# registers: GCC 10 and 11 do, in the heap and in the context switch among others. That gives every thread that comes by the larger
# context, and an image with KW_CFG_FPU=0 a fault. The sources of the application may calculate as they like.
# 이 트리의 C 소스는 정수만 계산하지만 FPU가 있는 CPU에서는 컴파일러가 FPU 레지스터에 값을 임시로 둘 수 있다. GCC 10과 11이 힙과
# 문맥 전환 등에서 그렇게 한다. 그러면 그곳을 지나는 모든 스레드의 문맥이 커지고 KW_CFG_FPU=0인 이미지에서는 fault가 난다.
# 애플리케이션 소스의 계산에는 제약이 없다.
function(kw_integer_only options file)
  string(FIND "${file}" "${KW_ROOT}/" at)
  if(KW_CPU_ISA STREQUAL "v7m-fp" AND at EQUAL 0 AND file MATCHES "\\.c$")
    set(${options} "${${options}};-mgeneral-regs-only" PARENT_SCOPE)
  endif()
endfunction()

# The value of an option inside kw_add_objects(); a component that names no option of the table is an error.
# kw_add_objects() 안에서 쓰는 옵션 값이다. 컴포넌트가 표에 없는 옵션을 지정하면 오류다.
macro(kw_config_value option out)
  string(REGEX REPLACE "^KW_CFG_" "" kw_name "${option}")
  if(NOT DEFINED CFG_${kw_name})
    message(FATAL_ERROR "component '${c}': no option '${option}' in ${KW_OPTION_TABLE}")
  endif()
  set(${out} "${CFG_${kw_name}}")
endmacro()

# kw_source_id_target(): the target kw_source_id, once per build tree. In EVERY build it looks up the commit of the sources
# and writes <build>/gen/source/kw_build_info.h, but only when the text changes: an unchanged commit compiles nothing.
# Only sets with KW_CFG_IMAGE_INFO depend on it.
# kw_source_id_target()은 빌드 트리마다 kw_source_id 타깃 하나를 만든다. 빌드할 때마다 소스 커밋을 찾아
# <build>/gen/source/kw_build_info.h를 쓰되 텍스트가 바뀔 때만 갱신한다. 커밋이 그대로면 컴파일하지 않는다. KW_CFG_IMAGE_INFO를
# 쓰는 집합만 이 타깃에 의존한다.
function(kw_source_id_target)
  if(TARGET kw_source_id)
    return()
  endif()
  set(roots ${KW_ROOT} ${KW_EXTRA_ROOTS} ${CMAKE_SOURCE_DIR})
  list(REMOVE_DUPLICATES roots)
  set(out ${CMAKE_BINARY_DIR}/gen/source/kw_build_info.h)
  add_custom_target(kw_source_id
    COMMAND ${CMAKE_COMMAND} "-DROOTS=${roots}" -DOUT=${out} -P ${KW_ROOT}/cmake/script/source_id.cmake
    BYPRODUCTS ${out}
    COMMENT "Commit of the sources" VERBATIM)
  if(KW_FRONT_END_ONLY)              # kwbuild.py only parses the sources of this tree: no build writes the header
                                     # kwbuild.py는 이 트리의 소스만 파싱한다. 헤더를 쓰는 빌드는 없다.
    execute_process(COMMAND ${CMAKE_COMMAND} "-DROOTS=${roots}" -DOUT=${out} -P ${KW_ROOT}/cmake/script/source_id.cmake
                    COMMAND_ERROR_IS_FATAL ANY)
  endif()
endfunction()

# Once per configure run.
# 설정을 실행할 때마다 한 번
function(kw_placeholder_warning)
  if(NOT KW_ALLOW_PLACEHOLDER)
    message(FATAL_ERROR "Board ${KW_BOARD} describes TEMPORARY placeholder hardware and KW_ALLOW_PLACEHOLDER is OFF")
  endif()
  get_property(told GLOBAL PROPERTY KW_PLACEHOLDER_TOLD)
  if(NOT told)
    set_property(GLOBAL PROPERTY KW_PLACEHOLDER_TOLD TRUE)
    message(WARNING "Board ${KW_BOARD} describes TEMPORARY placeholder hardware: no image of this tree runs on a chip")
  endif()
endfunction()

# kw_add_image(<name> <every argument of kw_add_objects> [EXPORTS ALL | <group>... [EXPORTS_FOR <module>...]]
#              [LINT_CPU <kind>])
# 이미지는 kw_add_image(<name> <kw_add_objects의 모든 인자> [EXPORTS ALL | <group>... [EXPORTS_FOR <module>...]] [LINT_CPU
# <kind>])로 추가한다.
#
# EXPORTS: the image has an export table for loadable modules (kw/kw_export.h, scripts/kwmod.py) and the target <name>.sdk
# with all that kw_add_module(... FIRMWARE <name> ...) needs. ALL: every group that the image has, for an image that takes
# modules nobody knows yet; groups that ALL does not contain may stand beside it. Else these groups; one that this image
# does not have is a note, a word that is no group an error.
# EXPORTS_FOR: the table holds only what these modules (targets of kw_add_module()) import. Another module cannot be loaded.
# LINT_CPU: for a test image that the simulator runs on a core with more registers than the board's (Cortex-M0+).
# EXPORTS를 쓰면 이미지에 로드 가능한 모듈용 내보내기 테이블(kw/kw_export.h, scripts/kwmod.py)이 생긴다. kw_add_module(...
# FIRMWARE <name> ...)에 필요한 것을 모두 담은 <name>.sdk 타깃도 만든다. ALL은 아직 어떤 모듈이 올지 모르는 이미지에서 가진 그룹을
# 모두 넣을 때 쓴다. ALL에 없는 그룹도 함께 적을 수 있다. 그 밖에는 지정한 그룹만 넣는다. 이미지에 없는 그룹은 안내하고 그룹이
# 아닌 단어는 오류로 처리한다. EXPORTS_FOR를 쓰면 지정한 모듈(kw_add_module() 타깃)이 가져오는 항목만 표에 담아 다른 모듈을 로드할
# 수 없다. LINT_CPU는 시뮬레이터가 보드보다 레지스터가 많은 코어(Cortex-M0+)에서 실행하는 테스트 이미지용이다.
#
# Target <name> (part of all) = <dir>/<name>.elf, .map, .bin, .img (kw_boot_image) and three gates that must exist:
# size.json, lint.txt, map.ok; a fourth with KW_CFG_SYS_HEAP=1: heap.json, what the image leaves of every RAM, which
# every link also prints. A tool that finds something writes no report, so the next build fails again.
# all에 포함되는 <name> 타깃은 <dir>/<name>.elf, .map, .bin, .img(kw_boot_image)와 필수 검사 결과 세 개(size.json, lint.txt,
# map.ok)로 구성된다. KW_CFG_SYS_HEAP=1이면 이미지가 RAM별로 남긴 양을 담은 heap.json이 네 번째로 추가된다. 링크할 때마다 이 값도
# 출력한다. 문제를 찾은 도구는 보고서를 쓰지 않으므로 다음 빌드도 다시 실패한다.
function(kw_add_image name)
  if(KW_ARCH STREQUAL "sim")
    message(FATAL_ERROR "kw_add_image(${name}): board ${KW_BOARD} has no images; use kw_add_host_test()")
  endif()
  if(name IN_LIST KW_BOARD_SKIP_IMAGES)
    message(STATUS "kw-rtos: image ${name} is not built (KW_BOARD_SKIP_IMAGES)")
    return()
  endif()
  # EXPORTS, EXPORTS_FOR and LINT_CPU are ours, everything else goes to kw_add_objects().
  # EXPORTS, EXPORTS_FOR, LINT_CPU는 여기서 쓰고 나머지는 kw_add_objects()에 넘긴다.
  set(exports)
  set(exports_for)
  set(lint_cpu)
  set(rest)
  set(to rest)
  foreach(arg ${ARGN})
    if(arg STREQUAL "EXPORTS" OR arg STREQUAL "EXPORTS_FOR" OR arg STREQUAL "LINT_CPU")
      string(TOLOWER ${arg} to)
    else()
      if(arg IN_LIST KW_SET_KEYWORDS)
        set(to rest)
      endif()
      list(APPEND ${to} "${arg}")
    endif()
  endforeach()
  if(NOT lint_cpu)
    set(lint_cpu ${KW_CPU})
  endif()
  if("EXPORTS" IN_LIST ARGN AND NOT exports OR "EXPORTS_FOR" IN_LIST ARGN AND NOT exports_for)
    message(FATAL_ERROR "${name}: expected EXPORTS ALL or EXPORTS <group>..., and behind it EXPORTS_FOR <module>... or nothing")
  elseif(exports_for AND NOT exports)
    message(FATAL_ERROR "${name}: EXPORTS_FOR needs EXPORTS")
  endif()
  # Two groups cost so much that ALL does not contain them: the sources with their lines are in the set on demand.
  # 두 그룹은 비용이 커서 ALL에 포함하지 않는다. 해당 행이 있는 소스는 요청할 때 집합에 넣는다.
  foreach(group libgcc64 libgcc64s)
    if(group IN_LIST exports)
      list(APPEND rest SOURCES ${KW_ROOT}/lib/libgcc/kw_${group}.c)
    endif()
  endforeach()
  cmake_parse_arguments(A "" "DTS" "" ${rest})
  if(A_DTS STREQUAL "none")
    message(FATAL_ERROR "${name}: DTS none is for object sets; an image needs the memory map of the board")
  endif()
  execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py limits ${name} ${KW_BUDGETS}
                  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
  if(rc)
    message(FATAL_ERROR "${name}: ${err}")
  endif()

  kw_add_objects(${name} ${rest})
  foreach(key DIR OBJECTS SOURCES DRIVERS FLAGS INCLUDES)
    get_property(${key} GLOBAL PROPERTY KW_SET_${name}_${key})
  endforeach()
  set(include_dirs ${INCLUDES})
  list(TRANSFORM INCLUDES PREPEND -I)
  set(compile ${FLAGS} ${INCLUDES})                    # the exact C compile line of the image
                                                       # 이미지의 정확한 C 컴파일 명령줄
  list(JOIN compile "\n" text)
  file(GENERATE OUTPUT ${DIR}/cflags.txt CONTENT "${text}\n")
  list(JOIN SOURCES "\n" text)
  file(GENERATE OUTPUT ${DIR}/sources.txt CONTENT "${text}\n")
  set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)

  # export table and module SDK
  # 내보내기 테이블과 모듈 SDK
  set(without_table ${OBJECTS})
  if(exports)
    list(JOIN DRIVERS "\n" text)
    file(GENERATE OUTPUT ${DIR}/drivers.txt CONTENT "${text}\n")
    kw_image_exports(${name} ${DIR} "${exports}" "${exports_for}" OBJECTS)
  endif()

  # link
  # 링크
  set(ld ${DIR}/image.ld)
  set(template ${KW_ROOT}/arch/common/image.ld.in)
  add_custom_command(OUTPUT ${ld}
    COMMAND ${CMAKE_C_COMPILER} ${compile} -E -P -x c -MD -MF ${ld}.d -MT ${ld} -o ${ld} ${template}
    DEPENDS ${template}
    DEPFILE ${ld}.d
    COMMENT "Linker script of ${name}" VERBATIM)
  set(link ${FLAGS})
  list(FILTER link INCLUDE REGEX "^-(m|O|flto|ffreestanding|ffunction-sections|fdata-sections)")
  add_executable(${name}.elf ${OBJECTS} ${ld})
  set_target_properties(${name}.elf PROPERTIES OUTPUT_NAME ${name} SUFFIX .elf LINKER_LANGUAGE C
                        RUNTIME_OUTPUT_DIRECTORY ${DIR} LINK_DEPENDS ${ld})
  set(map ${DIR}/${name}.map)
  kw_get_config(${name} KW_CFG_IMAGE_INFO info)
  set(build_id -Wl,--build-id=none)                    # a compiler may be built to write one by itself
                                                       # 컴파일러 자체가 하나를 쓰도록 빌드됐을 수 있다.
  if(info)
    set(build_id -Wl,--build-id=sha1)                  # 20 bytes over the finished image: arch/common/image.ld.in
                                                       # 완성된 이미지에서 구한 20바이트다(arch/common/image.ld.in).
  endif()
  target_link_options(${name}.elf PRIVATE ${link} ${KW_LINK_FLAGS} ${build_id} -Wl,-T${ld} -Wl,-Map=${map})
  target_link_libraries(${name}.elf PRIVATE -lgcc)

  # gates
  # 필수 검사
  set(elf $<TARGET_FILE:${name}.elf>)
  # No load image of an image that a gate refuses: the link and every gate remove it first.
  # 검사를 통과하지 못한 이미지의 로드 파일은 남기지 않는다. 링크와 각 검사를 시작할 때 먼저 지운다.
  set(drop ${CMAKE_COMMAND} -E rm -f ${DIR}/${name}.bin ${DIR}/${name}.img)
  add_custom_command(TARGET ${name}.elf PRE_LINK COMMAND ${drop} VERBATIM)
  file(GENERATE OUTPUT ${DIR}/objects.txt CONTENT "$<JOIN:${OBJECTS},\n>\n")
  add_custom_command(OUTPUT ${DIR}/size.json
    COMMAND ${drop}
    COMMAND ${tool}/kwsize.py check ${elf} --image ${name} --board ${KW_BOARD} --cpu ${KW_CPU}
            --facts ${DIR}/gen/devicetree_facts.h --map ${map} --budgets ${KW_BUDGETS}
            --path-names ${KW_PATH_NAMES} -o ${DIR}/size.json
    DEPENDS ${name}.elf ${KW_BUDGETS} ${DIR}/gen/devicetree_facts.h
            ${KW_ROOT}/scripts/kwsize.py ${KW_ROOT}/scripts/kwelf.py
    COMMENT "Size of ${name}" VERBATIM)
  set(isa ${KW_CPU_ISA})
  kw_get_config(${name} KW_CFG_FPU fpu)
  if(isa STREQUAL "v7m-fp" AND NOT fpu)
    set(isa v7m)                                       # this image leaves the FPU off: its instructions fault
                                                       # 이 이미지는 FPU를 끈 채로 두므로 FPU 명령이 fault를 일으킨다.
  endif()
  set(vectors)
  if(KW_ARCH STREQUAL "arm")                           # the table is the base of the image, by image.ld.in
                                                       # image.ld.in에 따라 테이블이 이미지의 기준 주소다.
    set(vectors --vectors __kw_image_start --facts ${DIR}/gen/devicetree_facts.h)
  endif()
  list(JOIN KW_CPU_ATTRS "," attrs)
  set(link_dir ${CMAKE_CURRENT_BINARY_DIR})            # the names in the link map are relative to it
                                                       # 링크 맵의 이름은 이 경로를 기준으로 한다.
  if(CMAKE_GENERATOR MATCHES "Ninja")
    set(link_dir ${CMAKE_BINARY_DIR})
  endif()
  add_custom_command(OUTPUT ${DIR}/lint.txt
    COMMAND ${drop}
    COMMAND ${tool}/kwlint.py ${elf} --isa ${isa} --cpu ${lint_cpu} "--attrs=${attrs}" ${vectors}
            --objects ${DIR}/objects.txt --nm ${KW_GCC_NM} --devicetree ${DIR}/gen/devicetree_generated.json --map ${map}
            -o ${DIR}/lint.txt
    DEPENDS ${name}.elf ${DIR}/gen/devicetree_facts.h ${DIR}/gen/devicetree_generated.json ${KW_ROOT}/include/kw/emmc.h ${KW_ROOT}/scripts/kwlint.py
            ${KW_ROOT}/scripts/kwelf.py
    WORKING_DIRECTORY ${link_dir}
    COMMENT "Instructions of ${name}" VERBATIM)
  set(roots ${KW_ROOT} ${KW_EXTRA_ROOTS})              # and the last storage check of every driver, also of one outside this tree
                                                       # 외부 드라이버를 포함한 모든 드라이버의 마지막 저장 장치 검사도 확인한다.
  list(TRANSFORM roots PREPEND "--root;")
  add_custom_command(OUTPUT ${DIR}/map.ok
    COMMAND ${drop}
    COMMAND ${tool}/kwcheck.py discarded ${map} --sources ${DIR}/sources.txt ${roots} -o ${DIR}/map.ok
    DEPENDS ${name}.elf ${KW_ROOT}/scripts/kwcheck.py
    COMMENT "Discarded sections and driver checks of ${name}" VERBATIM)
  set(heap)
  kw_get_config(${name} KW_CFG_SYS_HEAP sys_heap)
  if(sys_heap)
    set(heap ${DIR}/heap.json)
    add_custom_command(OUTPUT ${heap}
      COMMAND ${drop}
      COMMAND ${tool}/kwheap.py report ${elf} --json ${DIR}/gen/devicetree_generated.json --config ${DIR}/kw_autoconf.cmake
              --image ${name} -o ${heap}
      DEPENDS ${name}.elf ${DIR}/gen/devicetree_generated.json ${KW_ROOT}/scripts/kwheap.py ${KW_ROOT}/scripts/kwelf.py
      COMMENT "System heap of ${name}" VERBATIM)
  endif()
  add_custom_command(OUTPUT ${DIR}/${name}.bin
    COMMAND ${CMAKE_OBJCOPY} -O binary ${elf} ${DIR}/${name}.bin
    DEPENDS ${name}.elf ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok ${heap}
    COMMENT "Load image of ${name}" VERBATIM)
  kw_boot_image(${name} img)
  add_custom_target(${name} ALL
    DEPENDS ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok ${heap} ${DIR}/${name}.bin ${img})
  set_property(GLOBAL APPEND PROPERTY KW_IMAGES ${name})

  # For the target export-report only: the same image with an empty table. What it does not contain is in the image for
  # modules alone.
  # export-report 타깃 전용으로 같은 이미지의 테이블을 비운다. 여기서 빠진 부분은 모듈만을 위해 원래 이미지에 들어간 것이다.
  if(exports)
    file(CONFIGURE OUTPUT ${DIR}/no_exports.c @ONLY CONTENT
         "#include <kw/kw_export.h>\nconst kw_export_t kw_export_table[] = { { 0u, 0 } };\nconst uint32_t kw_export_count = 0u;\n")
    list(FILTER FLAGS EXCLUDE REGEX "^-flto")
    add_executable(${name}.bare.elf EXCLUDE_FROM_ALL ${without_table} ${DIR}/no_exports.c ${ld})
    set_target_properties(${name}.bare.elf PROPERTIES OUTPUT_NAME ${name}.bare SUFFIX .elf LINKER_LANGUAGE C
                          RUNTIME_OUTPUT_DIRECTORY ${DIR} LINK_DEPENDS ${ld})
    target_include_directories(${name}.bare.elf PRIVATE ${include_dirs})
    target_compile_options(${name}.bare.elf PRIVATE ${FLAGS})
    target_link_options(${name}.bare.elf PRIVATE ${link} ${KW_LINK_FLAGS} ${build_id} -Wl,-T${ld})
    target_link_libraries(${name}.bare.elf PRIVATE -lgcc)
    set_property(GLOBAL APPEND PROPERTY KW_EXPORT_IMAGES ${name})
  endif()
endfunction()

# kw_boot_image(<image> <out>), called by kw_add_image()
# kw_add_image()가 kw_boot_image(<image> <out>)을 호출한다.
#
# The file that a loader starts and the updater installs: <dir>/<image>.img = the load image behind a header with the
# version, the CPU kind and the identity of the board (scripts/kwimg.py). <out>: its path, or empty when
# KW_CFG_BOOT_VERSION is 0. The identity:
#   KW_BOARD_BOOT_CHIP_ID   (soc.cmake)    number of the chip, 1..0xFFFE
#   KW_BOARD_BOOT_BOARD_ID  (board.cmake)  number of the board; 0: the image runs on every board of the chip
#   KW_BOARD_BOOT_ALSO      (board.cmake)  list of further identities <chip>:<board> that the image may run on: other
#                                          boards of the same chip. Nothing at run time compares memory map, number of
#                                          cores and crash area of another chip with those the image is linked for
# 로더가 시작하고 업데이터가 설치하는 파일이다. <dir>/<image>.img는 버전, CPU 종류, 보드 식별 정보가 있는 헤더 뒤에 로드 이미지를
# 붙인 것이다(scripts/kwimg.py). <out>에는 경로를 넣되 KW_CFG_BOOT_VERSION이 0이면 비워 둔다. KW_BOARD_BOOT_CHIP_ID(soc.cmake)는
# 1..0xFFFE 범위의 칩 번호다. KW_BOARD_BOOT_BOARD_ID(board.cmake)는 보드 번호이며 0이면 해당 칩의 모든 보드에서 실행된다.
# KW_BOARD_BOOT_ALSO(board.cmake)는 같은 칩의 다른 보드 중 이미지가 실행될 수 있는 추가 <chip>:<board> 목록이다. 실행 중에는 다른
# 칩의 메모리 맵, 코어 수, 크래시 영역을 이미지 링크 대상과 비교하지 않는다.
function(kw_boot_image image out)
  set(${out} "" PARENT_SCOPE)
  foreach(name VERSION MIN_BL1 MIN_ROM ROLLBACK_LEVEL)
    kw_get_config(${image} KW_CFG_BOOT_${name} ${name})
  endforeach()
  if(VERSION EQUAL 0)
    return()
  endif()
  foreach(name CHIP_ID BOARD_ID)
    if("${KW_BOARD_BOOT_${name}}" STREQUAL "")
      message(FATAL_ERROR "${image}: KW_CFG_BOOT_VERSION asks for an image file, but no file of SoC ${KW_SOC} and board "
                          "${KW_BOARD} sets KW_BOARD_BOOT_${name}")
    endif()
  endforeach()
  set(ids)
  foreach(id ${KW_BOARD_BOOT_CHIP_ID}:${KW_BOARD_BOOT_BOARD_ID} ${KW_BOARD_BOOT_ALSO})
    if("${id};${KW_BOARD_BOOT_CHIP_ID}" MATCHES "^(0[xX][0-9A-Fa-f]+|[0-9]+):[^;]*;(0[xX][0-9A-Fa-f]+|[0-9]+)$")
      math(EXPR foreign "${CMAKE_MATCH_1} - ${CMAKE_MATCH_2}")
      if(foreign)
        message(FATAL_ERROR "KW_BOARD_BOOT_ALSO: an image is linked for the memory map and the cores of one chip: ${id} "
                            "names another chip id")
      endif()
    endif()                                            # anything else is refused by kwimg.py, with the reason
                                                       # 그 밖의 값은 kwimg.py가 이유를 알려 주고 거부한다.
    list(APPEND ids --id ${id})
  endforeach()
  get_property(dir GLOBAL PROPERTY KW_SET_${image}_DIR)
  include(${dir}/gen/devicetree_generated.cmake)       # the memory map
                                                       # 메모리 맵
  set(img ${dir}/${image}.img)
  # Removed first: kwimg.py may refuse its arguments before it touches the file, and Ninja leaves the result of a command
  # that fails. An image file of an earlier build could be flashed by mistake.
  # 먼저 지운다: kwimg.py는 파일을 건드리기 전에 인자를 거부할 수 있고, Ninja는 실패한 명령의 결과물을 그대로 둔다. 이전 빌드의
  # 이미지 파일이 실수로 기록될 수 있다.
  add_custom_command(OUTPUT ${img}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${img}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwimg.py pack $<TARGET_FILE:${image}.elf> -o ${img} --cpu ${KW_CPU} ${ids}
            --version ${VERSION} --min-bl1 ${MIN_BL1} --min-rom ${MIN_ROM} --rollback ${ROLLBACK_LEVEL}
            --code-ram ${KW_DT_CODE_RAM_BASE}:${KW_DT_CODE_RAM_SIZE} --loader-size ${KW_DT_LOADER_RAM_SIZE}
            --data-ram ${KW_DT_DATA_RAM_BASE}:${KW_DT_DATA_RAM_SIZE}
    DEPENDS ${image}.elf ${dir}/${image}.bin ${KW_ROOT}/scripts/kwimg.py ${KW_ROOT}/scripts/kwelf.py ${KW_ROOT}/scripts/kwmod.py
    COMMENT "Image file of ${image}" VERBATIM)
  set(${out} ${img} PARENT_SCOPE)
  # A derivative without a number of its own has that of its base: say where the numbers come from.
  # 자체 번호가 없는 파생 항목은 기반 번호를 쓰므로 번호의 출처를 표시한다.
  get_property(told GLOBAL PROPERTY KW_BOOT_ID_TOLD)
  if(NOT told)
    set_property(GLOBAL PROPERTY KW_BOOT_ID_TOLD TRUE)
    kw_chain_origin(SOC KW_BOARD_BOOT_CHIP_ID chip)
    kw_chain_origin(BOARD KW_BOARD_BOOT_BOARD_ID board)
    message(STATUS "kw-rtos: image files are for chip ${KW_BOARD_BOOT_CHIP_ID} (${chip}), "
                   "board ${KW_BOARD_BOOT_BOARD_ID} (${board}) ${KW_BOARD_BOOT_ALSO}")
  endif()
endfunction()

# A static archive silently drops objects that nobody refers to: none may exist in this tree.
# 정적 아카이브는 참조가 없는 오브젝트를 알리지 않고 빼므로 이 트리에 두면 안 된다.
function(kw_forbid_static_libraries)
  set(todo ${CMAKE_SOURCE_DIR})
  while(todo)
    list(POP_FRONT todo dir)
    get_property(sub DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
    list(APPEND todo ${sub})
    get_property(targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target ${targets})
      get_target_property(type ${target} TYPE)
      if(type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR "target '${target}' is a static library: use kw_component()")
      endif()
    endforeach()
  endwhile()
endfunction()

# Last call of the top-level file.
# 최상위 파일의 마지막 호출
function(kw_finish)
  kw_check_option_names()
  kw_forbid_static_libraries()
  if(KW_ARCH STREQUAL "sim")
    return()
  endif()
  get_property(images GLOBAL PROPERTY KW_IMAGES)
  get_property(modules GLOBAL PROPERTY KW_MODULES)
  add_custom_target(modules)                           # every module of this tree
                                                       # 이 트리의 모든 모듈
  if(modules)
    add_dependencies(modules ${modules})
  endif()
  # A line for a misspelt name would never be applied. The files of this tree name the images of this tree: a tree of an
  # application, which has others, looks at its own files only.
  # 이름이 틀린 줄은 적용되지 않는다. 이 트리의 파일은 이 트리의 이미지를 지정하므로 이미지가 다른 애플리케이션 트리에서는 자체
  # 파일만 본다.
  set(budgets)
  foreach(file ${KW_BUDGETS})
    string(FIND "${file}" "${CMAKE_SOURCE_DIR}/" at)
    if(at EQUAL 0 OR CMAKE_SOURCE_DIR STREQUAL KW_ROOT)
      list(APPEND budgets ${file})
    endif()
  endforeach()
  if(budgets)
    set(names ${modules})
    list(TRANSFORM names PREPEND "module:")
    list(PREPEND names ${images} ${KW_BOARD_SKIP_IMAGES})
    list(JOIN names "," names)
    execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py unused --names=${names} ${budgets}
                    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
    if(rc)
      message(FATAL_ERROR "${err}")
    endif()
  endif()
  set(report ${CMAKE_COMMAND} -E echo "No image in this tree")
  if(images)
    set(reports ${images})
    list(TRANSFORM reports REPLACE "^(.+)$" "${CMAKE_BINARY_DIR}/images/\\1/size.json")
    get_property(sizes GLOBAL PROPERTY KW_MODULE_SIZES)
    set(report ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py report ${reports} ${sizes})
  endif()
  # export-report: per image with EXPORTS what its export table holds and what it costs.
  # export-report는 EXPORTS를 쓰는 이미지별로 내보내기 테이블의 내용과 비용을 보여 준다.
  get_property(names GLOBAL PROPERTY KW_EXPORT_IMAGES)
  set(reports)
  set(depends)
  foreach(image ${names})
    set(dir ${CMAKE_BINARY_DIR}/images/${image})
    list(APPEND reports COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py exports ${dir}/${image}.elf
         --exports ${dir}/exports.json --without ${dir}/${image}.bare.elf)
    list(APPEND depends ${image} ${image}.bare.elf)
  endforeach()
  add_custom_target(size-report COMMAND ${report} ${reports} USES_TERMINAL VERBATIM)
  if(NOT reports)
    set(reports COMMAND ${CMAKE_COMMAND} -E echo "No image with EXPORTS in this tree")
  endif()
  add_custom_target(export-report ${reports} USES_TERMINAL VERBATIM)
  if(images)
    add_dependencies(size-report ${images} ${modules} ${depends})
  endif()
  if(depends)
    add_dependencies(export-report ${depends})
  endif()
endfunction()
