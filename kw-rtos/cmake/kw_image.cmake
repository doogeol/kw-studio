# Object sets and images. An object set is one configuration: its devicetree step, its kw_autoconf.h and
# its own objects of every source. An image is one object set that is linked, measured and checked.
#
# Everything generated for a set is in <build>/images/<set>/ and has one producer.

set(KW_C_FLAGS      -std=c11 -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)
# -Werror=undef: for assembly -Werror does not make an error of -Wundef.
# -ffile-prefix-map: no directory of the build machine in an image; debug information names files from the root,
# those of the n-th directory of KW_EXTRA_ROOTS as extra<n>/... The last option that matches a path wins, and an extra
# root may be a directory above this tree: its option comes first.
set(KW_ALL_FLAGS    -g -fno-common -Werror=undef -Werror=date-time)
set(kw_n 0)
foreach(kw_dir ${KW_EXTRA_ROOTS})
  math(EXPR kw_n "${kw_n} + 1")
  list(APPEND KW_ALL_FLAGS -ffile-prefix-map=${kw_dir}=extra${kw_n})
endforeach()
list(APPEND KW_ALL_FLAGS -ffile-prefix-map=${KW_ROOT}=. -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)
set(KW_TARGET_FLAGS -ffreestanding -ffunction-sections)
set(KW_LINK_FLAGS   -nostdlib -nostartfiles -Wl,--gc-sections -Wl,--sort-section=alignment
                    -Wl,--orphan-handling=error -Wl,--fatal-warnings)
# KW_BUDGETS: budgets.conf of the board and its bases, base first. Every call of kwsize.py gets all of them.
set(KW_BUDGETS)
foreach(kw_dir ${KW_BOARD_DIRS})
  file(GLOB kw_file CONFIGURE_DEPENDS ${kw_dir}/budgets.conf)
  list(PREPEND KW_BUDGETS ${kw_file})
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${KW_BUDGETS})
set(KW_SET_KEYWORDS KIND COMPONENTS SOURCES CONFIG PIN DTS DT_OVERLAYS DT_MODULES DT_ROOTS LTO DATA_SECTIONS OPTIMIZE)

# kw_add_objects(<set> KIND <bl0|bl1|firmware|host> COMPONENTS <component>... [SOURCES <file>...]
#     [CONFIG <NAME=VALUE>...] [PIN <NAME=VALUE>...]
#     [DTS <full|boot|none>] [DT_OVERLAYS <file>...] [DT_MODULES <driver>...] [DT_ROOTS <name>...]
#     [LTO <ON|OFF>] [DATA_SECTIONS <ON|OFF>] [OPTIMIZE <flag>])
function(kw_add_objects set)
  cmake_parse_arguments(A "" "KIND;DTS;LTO;DATA_SECTIONS;OPTIMIZE"
    "COMPONENTS;SOURCES;CONFIG;PIN;DT_OVERLAYS;DT_MODULES;DT_ROOTS" ${ARGN})
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "${set}: unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  if(NOT set MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
    message(FATAL_ERROR "'${set}': the name of a set or image is a C identifier (-D<name>_KW_CFG_X addresses it)")
  endif()
  if(KW_ARCH STREQUAL "sim")
    set(kinds host)
  else()
    set(kinds bl0 bl1 firmware)
  endif()
  if(NOT A_KIND IN_LIST kinds)
    message(FATAL_ERROR "${set}: board ${KW_BOARD} builds the kinds ${kinds}, not '${A_KIND}'")
  endif()
  # defaults per kind: DTS, LTO, OPTIMIZE
  set(defaults_bl0 boot ON -Os)
  set(defaults_bl1 boot ON -Os)
  set(defaults_firmware full OFF -Os)
  set(defaults_host none OFF -O2)
  set(i 0)
  foreach(key DTS LTO OPTIMIZE)
    if(NOT DEFINED A_${key})
      list(GET defaults_${A_KIND} ${i} A_${key})
    endif()
    math(EXPR i "${i} + 1")
  endforeach()
  if(NOT DEFINED A_DATA_SECTIONS)
    set(A_DATA_SECTIONS ON)
  endif()
  set(dir ${CMAKE_BINARY_DIR}/images/${set})
  file(MAKE_DIRECTORY ${dir})
  # an argument that the DTS mode would ignore is an error
  if(A_DTS STREQUAL "none" AND (A_DT_OVERLAYS OR A_DT_MODULES OR A_DT_ROOTS))
    message(FATAL_ERROR "${set}: DT_OVERLAYS, DT_MODULES and DT_ROOTS need DTS full or DTS boot")
  elseif(A_DTS STREQUAL "full" AND A_DT_ROOTS)
    message(FATAL_ERROR "${set}: DT_ROOTS belongs to DTS boot")
  elseif(A_DTS STREQUAL "boot" AND A_DT_MODULES)
    message(FATAL_ERROR "${set}: DT_MODULES belongs to DTS full")
  endif()

  # 1. devicetree: sets KW_DT_* here, writes ${dir}/gen/devicetree_*
  kw_chain_file(BOARD board.dts board_dts)
  if(NOT board_dts)
    set(board_dts ${KW_ROOT}/boards/${KW_BOARD}/board.dts)          # until step F3: KW_BOARD_MEMORY
  endif()
  if(A_DTS STREQUAL "full")
    kw_dts_generate(${set} BOARD_DTS ${board_dts} OVERLAYS ${A_DT_OVERLAYS} MODEL full MODULES ${A_DT_MODULES})
  elseif(A_DTS STREQUAL "boot")
    kw_dts_generate(${set} BOARD_DTS ${board_dts} OVERLAYS ${A_DT_OVERLAYS} MODEL none ROOTS ${A_DT_ROOTS})
  elseif(A_DTS STREQUAL "none")
    kw_dts_generate(${set} MODEL full)
  else()
    message(FATAL_ERROR "${set}: DTS is full, boot or none, not '${A_DTS}'")
  endif()
  if(KW_DT_PLACEHOLDER)
    kw_placeholder_warning()
  endif()

  # 2. configuration: every value of the set as CFG_<name>
  set(common ${KW_CPU_FLAGS} ${A_OPTIMIZE} ${KW_ALL_FLAGS})
  if(NOT A_KIND STREQUAL "host")
    list(APPEND common ${KW_TARGET_FLAGS})
    if(A_DATA_SECTIONS)
      list(APPEND common -fdata-sections)
    endif()
  endif()
  if(A_LTO)
    list(APPEND common -flto)
  endif()
  list(APPEND common ${KW_USER_FLAGS})               # the words of CMAKE_C_FLAGS
  # <root>/soc, <root>/boards: a derived header includes the one of its base as <base/kw_soc.h>
  set(roots)
  foreach(folder soc boards)
    foreach(root ${KW_ROOTS})
      list(APPEND roots ${root}/${folder})
    endforeach()
  endforeach()
  set(includes ${KW_ROOT}/include ${KW_ROOT}/arch/${KW_ARCH}/include ${KW_SOC_DIRS} ${KW_BOARD_DIRS} ${roots}
               ${dir} ${KW_DT_INCLUDE_DIRS})
  if(A_KIND STREQUAL "host")                         # a test may hold drivers of its own
    list(APPEND includes ${KW_ROOT}/arch/sim ${KW_ROOT}/tests/harness ${KW_ROOT}/tests/models)
  endif()
  list(TRANSFORM includes PREPEND -I OUTPUT_VARIABLE probe_includes)
  kw_config_resolve(${set} KIND ${A_KIND} DIR ${dir} FACTS ${dir}/gen/devicetree_facts.h
                    FLAGS ${common} -std=c11 ${probe_includes} CONFIG ${A_CONFIG} PIN ${A_PIN})
  include(${dir}/kw_autoconf.cmake)

  # 3. sources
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
    foreach(key SOURCES INCLUDES ENABLE KINDS THIRD_PARTY TARGET_ONLY OPTIONS)
      get_property(${key} GLOBAL PROPERTY KW_COMP_${c}_${key})
    endforeach()
    if(TARGET_ONLY AND A_KIND STREQUAL "host")
      continue()
    endif()
    if(NOT A_KIND IN_LIST KINDS)
      message(FATAL_ERROR "${set}: component '${c}' may not be part of a ${A_KIND} image (KINDS ${KINDS})")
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
      if(OPTIONS)
        set_property(SOURCE ${file} PROPERTY COMPILE_OPTIONS "${OPTIONS}")
      endif()
    endforeach()
    list(APPEND includes ${INCLUDES})
  endforeach()
  if(EXISTS ${dir}/gen/devicetree_generated.c)
    list(APPEND normal ${dir}/gen/devicetree_generated.c)
  endif()
  foreach(file ${KW_DT_DRIVER_SOURCES} ${KW_DT_CLASS_SOURCES})
    if(IS_ABSOLUTE "${file}")                        # the driver of a root outside the tree
      list(APPEND normal ${file})
    else()
      list(APPEND normal ${KW_ROOT}/drivers/${file})
    endif()
  endforeach()
  # Unix Makefiles does not see a forced include in assembly. Append: another set of this directory may
  # compile the same file.
  foreach(file ${normal})
    if(file MATCHES "\\.S$")
      set_property(SOURCE ${file} APPEND PROPERTY OBJECT_DEPENDS
                   ${dir}/kw_autoconf.h ${dir}/gen/devicetree_facts.h ${KW_OPTION_TABLE})
    endif()
  endforeach()

  # 4. objects
  list(APPEND common -include ${dir}/kw_autoconf.h)
  set(flags_normal ${common} "$<$<COMPILE_LANGUAGE:C>:${KW_C_FLAGS}>")
  set(flags_tp     ${common} -std=c99 -w)
  set(objects)
  set(targets)
  foreach(part normal tp)
    if(${part})
      add_library(${set}.${part} OBJECT ${${part}})
      target_include_directories(${set}.${part} PRIVATE ${includes})
      target_compile_options(${set}.${part} PRIVATE ${flags_${part}})
      list(APPEND targets ${set}.${part})
      list(APPEND objects $<TARGET_OBJECTS:${set}.${part}>)
    endif()
  endforeach()

  # 5. the handle
  set_property(GLOBAL APPEND PROPERTY KW_SETS ${set})
  set_property(GLOBAL PROPERTY KW_SET_${set}_DIR ${dir})
  set_property(GLOBAL PROPERTY KW_SET_${set}_OBJECTS "${objects}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_SOURCES "${normal}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_TARGETS "${targets}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_FLAGS "${common};${KW_C_FLAGS}")
  set_property(GLOBAL PROPERTY KW_SET_${set}_INCLUDES "${includes}")
endfunction()

# The value of an option inside kw_add_objects(); a component that names no option of the table is an error.
macro(kw_config_value option out)
  string(REGEX REPLACE "^KW_CFG_" "" kw_name "${option}")
  if(NOT DEFINED CFG_${kw_name})
    message(FATAL_ERROR "component '${c}': no option '${option}' in ${KW_OPTION_TABLE}")
  endif()
  set(${out} "${CFG_${kw_name}}")
endmacro()

# Once per configure run.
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

# kw_add_image(<name> <every argument of kw_add_objects> [EXPORTS <manifest.exp>...] [LINT_CPU <kind>])
#
# LINT_CPU: for a test image that the simulator runs on a core with more registers than the board's (Cortex-M0+).
#
# Target <name> (part of all) = <dir>/<name>.elf, .map, .bin and three gates that must exist:
# size.json, lint.txt, map.ok. A tool that finds something writes no report, so the next build fails again.
function(kw_add_image name)
  if(KW_ARCH STREQUAL "sim")
    message(FATAL_ERROR "kw_add_image(${name}): board ${KW_BOARD} has no images; use kw_add_host_test()")
  endif()
  if(name IN_LIST KW_BOARD_SKIP_IMAGES)
    message(STATUS "kw-rtos: image ${name} is not built (KW_BOARD_SKIP_IMAGES)")
    return()
  endif()
  # EXPORTS and LINT_CPU are ours, everything else goes to kw_add_objects().
  set(exports)
  set(lint_cpu)
  set(rest)
  set(to rest)
  foreach(arg ${ARGN})
    if(arg STREQUAL "EXPORTS")
      set(to exports)
    elseif(arg STREQUAL "LINT_CPU")
      set(to lint_cpu)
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
  cmake_parse_arguments(A "" "KIND;DTS" "" ${rest})
  if(A_DTS STREQUAL "none")
    message(FATAL_ERROR "${name}: DTS none is for object sets; an image needs the memory map of the board")
  endif()
  if(exports AND NOT A_KIND STREQUAL "firmware")
    message(FATAL_ERROR "${name}: only a firmware image has EXPORTS")
  endif()
  execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py limits ${name} kind:${A_KIND} ${KW_BUDGETS}
                  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
  if(rc)
    message(FATAL_ERROR "${name}: ${err}")
  endif()

  kw_add_objects(${name} ${rest})
  foreach(key DIR OBJECTS SOURCES FLAGS INCLUDES)
    get_property(${key} GLOBAL PROPERTY KW_SET_${name}_${key})
  endforeach()
  list(TRANSFORM INCLUDES PREPEND -I)
  set(compile ${FLAGS} ${INCLUDES})                    # the exact C compile line of the image
  list(JOIN compile "\n" text)
  file(GENERATE OUTPUT ${DIR}/cflags.txt CONTENT "${text}\n")
  set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)
  string(TOUPPER ${A_KIND} KIND)

  # export table and module SDK
  if(exports)
    kw_image_exports(${name} ${DIR} "${exports}" OBJECTS)
  endif()

  # link
  set(ld ${DIR}/image.ld)
  set(template ${KW_ROOT}/arch/common/image.ld.in)
  add_custom_command(OUTPUT ${ld}
    COMMAND ${CMAKE_C_COMPILER} ${compile} -DKW_IMAGE_${KIND}=1 -E -P -x c -MD -MF ${ld}.d -MT ${ld} -o ${ld} ${template}
    DEPENDS ${template}
    DEPFILE ${ld}.d
    COMMENT "Linker script of ${name}" VERBATIM)
  set(link ${FLAGS})
  list(FILTER link INCLUDE REGEX "^-(m|O|flto|ffreestanding|ffunction-sections|fdata-sections)")
  add_executable(${name}.elf ${OBJECTS} ${ld})
  set_target_properties(${name}.elf PROPERTIES OUTPUT_NAME ${name} SUFFIX .elf LINKER_LANGUAGE C
                        RUNTIME_OUTPUT_DIRECTORY ${DIR} LINK_DEPENDS ${ld})
  set(map ${DIR}/${name}.map)
  target_link_options(${name}.elf PRIVATE ${link} ${KW_LINK_FLAGS} -Wl,-T${ld} -Wl,-Map=${map})
  target_link_libraries(${name}.elf PRIVATE -lgcc)

  # gates
  set(elf $<TARGET_FILE:${name}.elf>)
  # No load image of an image that a gate refuses: the link and every gate remove it first.
  set(drop ${CMAKE_COMMAND} -E rm -f ${DIR}/${name}.bin)
  add_custom_command(TARGET ${name}.elf PRE_LINK COMMAND ${drop} VERBATIM)
  file(GENERATE OUTPUT ${DIR}/objects.txt CONTENT "$<JOIN:${OBJECTS},\n>\n")
  list(JOIN SOURCES "\n" text)
  file(GENERATE OUTPUT ${DIR}/sources.txt CONTENT "${text}\n")
  add_custom_command(OUTPUT ${DIR}/size.json
    COMMAND ${drop}
    COMMAND ${tool}/kwsize.py check ${elf} --image ${name} --kind ${A_KIND} --board ${KW_BOARD} --cpu ${KW_CPU}
            --facts ${DIR}/gen/devicetree_facts.h --map ${map} --budgets ${KW_BUDGETS} -o ${DIR}/size.json
    DEPENDS ${name}.elf ${KW_BUDGETS} ${DIR}/gen/devicetree_facts.h
            ${KW_ROOT}/scripts/kwsize.py ${KW_ROOT}/scripts/kwelf.py
    COMMENT "Size of ${name}" VERBATIM)
  set(isa ${KW_CPU_ISA})
  if(NOT A_KIND STREQUAL "firmware" AND isa STREQUAL "v7m-fp")
    set(isa v7m)                                       # BL0 and BL1 never switch the FPU on
  endif()
  set(deny)
  if(EXISTS ${KW_ROOT}/boot/${A_KIND}/forbidden.txt)
    set(deny ${KW_ROOT}/boot/${A_KIND}/forbidden.txt)
  endif()
  set(vectors)
  if(KW_ARCH STREQUAL "arm")                           # the table is the base of the image, by image.ld.in
    set(vectors --vectors __kw_image_start)
  endif()
  list(JOIN KW_CPU_ATTRS "," attrs)
  add_custom_command(OUTPUT ${DIR}/lint.txt
    COMMAND ${drop}
    COMMAND ${tool}/kwlint.py ${elf} --isa ${isa} --cpu ${lint_cpu} "--attrs=${attrs}" ${vectors}
            --objects ${DIR}/objects.txt --nm ${KW_GCC_NM}
            "$<$<BOOL:${deny}>:--deny=${deny}>" -o ${DIR}/lint.txt
    DEPENDS ${name}.elf ${deny} ${KW_ROOT}/scripts/kwlint.py ${KW_ROOT}/scripts/kwelf.py
    COMMENT "Instructions of ${name}" COMMAND_EXPAND_LISTS VERBATIM)
  add_custom_command(OUTPUT ${DIR}/map.ok
    COMMAND ${drop}
    COMMAND ${tool}/kwcheck.py discarded ${map} --sources ${DIR}/sources.txt -o ${DIR}/map.ok
    DEPENDS ${name}.elf ${KW_ROOT}/scripts/kwcheck.py
    COMMENT "Discarded sections of ${name}" VERBATIM)
  add_custom_command(OUTPUT ${DIR}/${name}.bin
    COMMAND ${CMAKE_OBJCOPY} -O binary ${elf} ${DIR}/${name}.bin
    DEPENDS ${name}.elf ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok
    COMMENT "Load image of ${name}" VERBATIM)
  add_custom_target(${name} ALL
    DEPENDS ${DIR}/size.json ${DIR}/lint.txt ${DIR}/map.ok ${DIR}/${name}.bin)
  set_property(GLOBAL APPEND PROPERTY KW_IMAGES ${name})
endfunction()

# A static archive silently drops objects that nobody refers to: none may exist in this tree.
function(kw_forbid_static_libraries)
  set(todo ${KW_ROOT})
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
function(kw_finish)
  kw_check_option_names()
  kw_forbid_static_libraries()
  if(KW_ARCH STREQUAL "sim")
    return()
  endif()
  get_property(images GLOBAL PROPERTY KW_IMAGES)
  if(KW_BUDGETS)                                       # a line for a misspelt name would never be applied
    get_property(names GLOBAL PROPERTY KW_MODULES)
    list(TRANSFORM names PREPEND "module:")
    list(PREPEND names ${images} ${KW_BOARD_SKIP_IMAGES})
    list(JOIN names "," names)
    execute_process(COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py unused --names=${names} ${KW_BUDGETS}
                    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
    if(rc)
      message(FATAL_ERROR "${err}")
    endif()
  endif()
  set(report ${CMAKE_COMMAND} -E echo "No image in this tree")
  if(images)
    set(reports ${images})
    list(TRANSFORM reports REPLACE "^(.+)$" "${CMAKE_BINARY_DIR}/images/\\1/size.json")
    set(report ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwsize.py report ${reports})
  endif()
  add_custom_target(size-report COMMAND ${report} USES_TERMINAL VERBATIM)
  if(images)
    add_dependencies(size-report ${images})
  endif()
endfunction()
