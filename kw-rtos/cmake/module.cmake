# Loadable modules: the export step of a firmware image, its module SDK, and kw_add_module().
#
# The build tree includes this file, and every SDK directory holds a copy of it. A project outside the tree
# needs only the SDK and a toolchain file:
#   include(<sdk>/module.cmake)
#   kw_add_module(my_driver SDK <sdk> SOURCES my_driver.c)

if(NOT KW_PYTHON)
  set(KW_PYTHON python3)
endif()

# kw_image_exports(<image> <dir> "<groups>" "<modules>" <objects-var>)
#
# Called by kw_add_image() of an image with EXPORTS. The build writes <dir>/cflags.txt (the exact C compile line of the
# image, one argument per line), <dir>/sources.txt (the sources of its set, one per line) and <dir>/drivers.txt (those
# that a binding names: no export line may stand there).
# <groups>: the words of EXPORTS; <modules>: the targets of EXPORTS_FOR, or empty.
# Two commands, so that the build graph has no cycle: "exports" makes keys, SDK and exports.json from the sources, and
# the modules are built from the keys; "table" makes kw_exports.c from exports.json and, with EXPORTS_FOR, from the
# finished module files. Appends the object of the table to <objects-var> and creates the target <image>.sdk: <dir>/sdk/, all that a module build needs.
function(kw_image_exports image dir groups modules objects_var)
  get_property(flags GLOBAL PROPERTY KW_SET_${image}_FLAGS)
  get_property(includes GLOBAL PROPERTY KW_SET_${image}_INCLUDES)
  set(sdk ${dir}/sdk)
  set(scripts ${KW_ROOT}/scripts)
  get_property(files GLOBAL PROPERTY KW_SET_${image}_SOURCES)     # sources.txt comes with the build files only

  # 1. the keys. They are written only when they change, so that modules are not rebuilt for nothing;
  #    they are BYPRODUCTS because the Makefile generator touches every OUTPUT.
  # The SDK gets three directories as a whole (step 2): the public headers, the generated public headers and
  # the header directory of the architecture. The export step adds every other header that the headers of
  # the KW_EXPORT_HEADER lines include (application, C library, third party). The directories of chips and boards stay
  # out: no key covers what a module would compile in from there.
  set(roots ${KW_ROOT}/include ${CMAKE_BINARY_DIR}/gen/include ${KW_ROOT}/arch/${KW_ARCH}/include)
  set(options --cc ${CMAKE_C_COMPILER} --cflags-file ${dir}/cflags.txt --sdk-include ${sdk}/include)
  foreach(skip ${roots} ${dir} ${KW_SOC_DIRS} ${KW_BOARD_DIRS})
    list(APPEND options --sdk-skip ${skip})
  endforeach()
  foreach(root ${KW_ROOTS})
    list(APPEND options --sdk-skip ${root}/soc --sdk-skip ${root}/boards)
  endforeach()
  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")            # only GCC describes the declarations
    set(options --cc ${CMAKE_C_COMPILER} --cflags-file ${dir}/cflags.txt --no-digest)
  endif()
  # The baseline of the board, or else of the nearest board it is derived from (KW_BOARD_DIRS of the top-level
  # file: the directories of the board and of its bases, the board first). A base with another CPU kind has
  # nothing to say: its module files do not load here anyway.
  set(baseline)
  set(board_dirs ${KW_BOARD_DIRS})
  if(NOT board_dirs)
    set(board_dirs ${KW_ROOT}/boards/${KW_BOARD})
  endif()
  list(GET board_dirs 0 own)
  foreach(board_dir ${board_dirs})
    file(GLOB file CONFIGURE_DEPENDS ${board_dir}/abi/${image}.keys)
    if(file)
      file(STRINGS ${file} line LIMIT_COUNT 1)
      if(board_dir STREQUAL own OR line MATCHES " cpu=${KW_CPU} ")
        set(baseline ${file})
        list(APPEND options --baseline ${baseline} --strict)
      else()
        message(STATUS "kw-rtos: ${image}: ${file} is for another CPU kind: no ABI gate")
      endif()
      break()
    endif()
  endforeach()
  file(MAKE_DIRECTORY ${sdk})
  # The depfile names the public headers of the probe and every header of the scan, private ones included:
  # a changed option test in one of them may switch a line on or off.
  add_custom_command(OUTPUT ${dir}/exports.json
    BYPRODUCTS ${sdk}/exports.keys ${sdk}/exports.abi
    COMMAND ${KW_PYTHON} -B ${scripts}/kwmod.py exports --cpu ${KW_CPU} --json ${dir}/exports.json
            --keys ${sdk}/exports.keys --abi-text ${sdk}/exports.abi --depfile ${dir}/exports.d
            ${options} --driver-sources ${dir}/drivers.txt --sources ${dir}/sources.txt
    DEPENDS ${files} ${baseline} ${dir}/cflags.txt ${dir}/sources.txt ${dir}/drivers.txt
            ${scripts}/kwmod.py ${scripts}/kwid.py ${scripts}/kwelf.py
    DEPFILE ${dir}/exports.d
    COMMENT "Exports of ${image}" VERBATIM)

  # 2. the SDK: copies, so that nothing outside the directory can leak into a module build
  set(copies kw_autoconf.h=${dir}/kw_autoconf.h devicetree_facts.h=${dir}/gen/devicetree_facts.h
             module.cmake=${KW_ROOT}/cmake/module.cmake)
  foreach(file kwmod.py kwid.py kwelf.py kwmod.ld)
    list(APPEND copies ${file}=${scripts}/${file})
  endforeach()
  foreach(root ${roots})                               # whole directories, see above
    file(GLOB_RECURSE headers RELATIVE ${root} CONFIGURE_DEPENDS ${root}/*.h)
    foreach(header ${headers})
      list(APPEND copies include/${header}=${root}/${header})
    endforeach()
  endforeach()
  set(outputs)
  foreach(copy ${copies})
    string(REGEX MATCH "^([^=]*)=(.*)$" copy "${copy}")
    set(to ${sdk}/${CMAKE_MATCH_1})
    set(from ${CMAKE_MATCH_2})
    add_custom_command(OUTPUT ${to} COMMAND ${CMAKE_COMMAND} -E copy ${from} ${to} DEPENDS ${from} VERBATIM)
    list(APPEND outputs ${to})
  endforeach()
  # The flags of the image without paths, link-time optimisation and the forced header. Read by
  # kw_add_module() while it configures, therefore written now.
  set(module_flags ${flags})
  list(FILTER module_flags EXCLUDE REGEX "^(-include|/.*|-f[a-z]+-prefix-map=.*|-flto.*)$")
  list(JOIN module_flags "\n" text)
  file(CONFIGURE OUTPUT ${sdk}/cflags.txt CONTENT "${text}\n" @ONLY)
  add_custom_target(${image}.sdk ALL DEPENDS ${dir}/exports.json ${outputs})

  # 3. the table: the chosen groups; with EXPORTS_FOR only the keys that these module files import. The modules are
  #    declared behind the image, so where their files are is known when the build files are written.
  list(JOIN groups "," groups)
  set(for)
  set(kwms)
  foreach(module ${modules})
    list(APPEND kwms $<TARGET_PROPERTY:${module},KW_MODULE_FILE>)
  endforeach()
  if(kwms)
    list(JOIN kwms "," for)
    set(for --for ${for})
  endif()
  add_custom_command(OUTPUT ${dir}/kw_exports.c
    COMMAND ${KW_PYTHON} -B ${scripts}/kwmod.py table --json ${dir}/exports.json --groups ${groups} ${for}
            -o ${dir}/kw_exports.c
    DEPENDS ${dir}/exports.json ${kwms} ${modules} ${scripts}/kwmod.py
    COMMENT "Export table of ${image}" VERBATIM)

  # 4. the object of the table: flags of the image, never LTO (the linker must see its references)
  list(FILTER flags EXCLUDE REGEX "^-flto")
  add_library(${image}.exports OBJECT ${dir}/kw_exports.c)
  add_dependencies(${image}.exports ${image}.sdk)
  target_include_directories(${image}.exports PRIVATE ${includes})
  target_compile_options(${image}.exports PRIVATE ${flags})
  set(${objects_var} ${${objects_var}} $<TARGET_OBJECTS:${image}.exports> PARENT_SCOPE)
endfunction()

# kw_add_module(<name> FIRMWARE <image> | SDK <directory>
#               SOURCES <file>... [INCLUDES <directory>...]
#               [KIND <driver|app>] [STACK <bytes>] [PRIO <n>] [VERSION <n>])
#
# Target <name> (part of all): ${CMAKE_CURRENT_BINARY_DIR}/<name>.kwm, <name>.elf, <name>.map.
# FIRMWARE: an image of this build with EXPORTS. SDK: the sdk directory of any firmware build.
# KIND app: a program with a plain main(); its name is <name>, STACK is mandatory, PRIO defaults to the
# firmware's KW_CFG_MOD_APP_PRIO, VERSION to 0. Without KIND (or KIND driver) the source holds KW_MODULE() or
# KW_APP(), which says all this itself.
# INCLUDES: where the module has headers of its own, besides the directory of the source; the headers of the SDK come first.
function(kw_add_module name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "FIRMWARE;SDK;KIND;STACK;PRIO;VERSION" "SOURCES;INCLUDES")
  if(A_UNPARSED_ARGUMENTS OR NOT A_SOURCES OR (A_FIRMWARE AND A_SDK) OR NOT (A_FIRMWARE OR A_SDK))
    message(FATAL_ERROR "kw_add_module(${name}): expected FIRMWARE <image> or SDK <directory>, and SOURCES <file>...")
  endif()
  if(A_KIND STREQUAL "app")
    if(NOT A_STACK)
      message(FATAL_ERROR "kw_add_module(${name}): KIND app needs STACK <bytes>")
    endif()
    set(pack --type app --name ${name} --stack ${A_STACK})
    if(DEFINED A_PRIO)
      list(APPEND pack --prio ${A_PRIO})
    endif()
    if(DEFINED A_VERSION)
      list(APPEND pack --version ${A_VERSION})
    endif()
  elseif((A_KIND AND NOT A_KIND STREQUAL "driver") OR DEFINED A_STACK OR DEFINED A_PRIO OR DEFINED A_VERSION)
    message(FATAL_ERROR "kw_add_module(${name}): KIND is driver or app; STACK, PRIO and VERSION belong to KIND app")
  endif()

  if(A_FIRMWARE)
    if(A_FIRMWARE IN_LIST KW_BOARD_SKIP_IMAGES)
      message(STATUS "kw-rtos: module ${name} is not built: board ${KW_BOARD} skips ${A_FIRMWARE}")
      return()
    endif()
    if(NOT TARGET ${A_FIRMWARE}.sdk)
      message(FATAL_ERROR "kw_add_module(${name}): ${A_FIRMWARE} is not an image with EXPORTS")
    endif()
    get_property(sdk GLOBAL PROPERTY KW_SET_${A_FIRMWARE}_DIR)
    string(APPEND sdk /sdk)
    set(cpu ${KW_CPU})
    set(after ${A_FIRMWARE}.sdk)
  else()
    get_filename_component(sdk "${A_SDK}" ABSOLUTE)
    if(NOT EXISTS ${sdk}/exports.keys OR NOT EXISTS ${sdk}/cflags.txt)
      message(FATAL_ERROR "kw_add_module(${name}): ${sdk} is not a module SDK")
    endif()
    file(STRINGS ${sdk}/exports.keys line LIMIT_COUNT 1)
    string(REGEX REPLACE "^.* cpu=([^ ]+).*$" "\\1" cpu "${line}")
    set(after)
    # Both are read while CMake configures: an SDK that is renewed in place configures the project again.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${sdk}/exports.keys ${sdk}/cflags.txt)
  endif()
  if(NOT cpu MATCHES "^rv32" AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 10.3)
    message(FATAL_ERROR "kw_add_module(${name}): ${CMAKE_C_COMPILER} is GCC ${CMAKE_C_COMPILER_VERSION}, which is too old: a module "
                        "needs arm-none-eabi-gcc 10.3 or later")
  endif()
  file(STRINGS ${sdk}/cflags.txt flags)

  # A module is one relocatable block: no sections per function (they only add padding), addresses in whole
  # 32-bit words (Arm) or formed PC-relatively (RISC-V), no linker relaxation.
  set(compile -DKW_MODULE_BUILD=1 -fno-function-sections -fno-data-sections -fno-common -fno-pic
              -fno-unwind-tables -fno-asynchronous-unwind-tables)
  set(link -nostdlib -nostartfiles -Wl,-q -Wl,-e,0 -Wl,-T${sdk}/kwmod.ld
           -Wl,--fatal-warnings)
  if(cpu MATCHES "^rv32")
    list(APPEND compile -mcmodel=medany -mno-relax -msmall-data-limit=0)
    list(APPEND link -Wl,--no-relax)
  else()
    list(APPEND compile -mlong-calls -mword-relocations)       # the address of an import is a literal of its caller
  endif()
  # Headers come from the SDK and, for <stdint.h> and its like, from the compiler. Those of a C library that lies beside the
  # compiler describe functions and types that the firmware does not have.
  set(own)
  foreach(dir include include-fixed)
    execute_process(COMMAND ${CMAKE_C_COMPILER} ${flags} -print-file-name=${dir}
                    OUTPUT_VARIABLE dir OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(IS_ABSOLUTE "${dir}" AND IS_DIRECTORY "${dir}")
      list(APPEND own "SHELL:-isystem \"${dir}\"")
    endif()
  endforeach()
  if(own)
    list(APPEND compile -nostdinc ${own})
  endif()
  add_library(${name}.obj OBJECT ${A_SOURCES})
  target_compile_options(${name}.obj PRIVATE ${flags} ${compile} "SHELL:-include \"${sdk}/kw_autoconf.h\"")
  target_include_directories(${name}.obj PRIVATE ${sdk}/include ${sdk} ${A_INCLUDES})
  if(after)
    add_dependencies(${name}.obj ${after})
  endif()

  execute_process(COMMAND ${CMAKE_C_COMPILER} ${flags} -print-libgcc-file-name
                  OUTPUT_VARIABLE libgcc OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${name})
  set(kwmod ${KW_PYTHON} -B ${sdk}/kwmod.py)
  add_custom_command(OUTPUT ${out}.kwm
    BYPRODUCTS ${out}.stubs.S ${out}.elf ${out}.map
    # Removed first: a step below may fail, and Ninja leaves the result of an earlier build in place.
    COMMAND ${CMAKE_COMMAND} -E rm -f ${out}.kwm
    COMMAND ${kwmod} stubs --cpu ${cpu} --keys ${sdk}/exports.keys --libgcc ${libgcc} -o ${out}.stubs.S
            $<TARGET_OBJECTS:${name}.obj>
    COMMAND ${CMAKE_C_COMPILER} ${flags} ${link} -Wl,-Map=${out}.map $<TARGET_OBJECTS:${name}.obj>
            ${out}.stubs.S -lgcc -o ${out}.elf
    COMMAND ${kwmod} pack --cpu ${cpu} --keys ${sdk}/exports.keys ${pack} -o ${out}.kwm ${out}.elf
    DEPENDS ${name}.obj $<TARGET_OBJECTS:${name}.obj> ${after} ${sdk}/exports.keys ${sdk}/kwmod.ld
            ${sdk}/kwmod.py ${sdk}/kwelf.py
    COMMENT "Module ${name}" COMMAND_EXPAND_LISTS VERBATIM)
  set(files ${out}.kwm)

  # In the tree: the same gates as for an image (scripts/kwlint.py, scripts/kwsize.py).
  if(DEFINED KW_CPU_ISA AND EXISTS "${KW_ROOT}/scripts/kwlint.py")
    set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)
    set(budgets ${KW_BUDGETS})                         # of the board and of its bases
    set(size ${out}.size.json)
    if(A_FIRMWARE)                                     # the size table finds it beside the report of the image
      get_filename_component(size "${sdk}/../modules" ABSOLUTE)
      file(MAKE_DIRECTORY ${size})
      string(APPEND size /${name}.size.json)
    endif()
    add_custom_command(OUTPUT ${out}.lint.txt
      COMMAND ${tool}/kwlint.py ${out}.elf --isa ${KW_CPU_ISA} --cpu ${KW_CPU} -o ${out}.lint.txt
      DEPENDS ${out}.kwm ${KW_ROOT}/scripts/kwlint.py
      COMMENT "Instructions of module ${name}" VERBATIM)
    add_custom_command(OUTPUT ${size}
      COMMAND ${tool}/kwsize.py module ${out}.kwm --name ${name} --board ${KW_BOARD} --budgets ${budgets}
              --path-names ${KW_PATH_NAMES} -o ${size}
      DEPENDS ${out}.kwm ${budgets} ${KW_ROOT}/scripts/kwsize.py
      COMMENT "Size of module ${name}" VERBATIM)
    list(APPEND files ${out}.lint.txt ${size})
    set_property(GLOBAL APPEND PROPERTY KW_MODULE_SIZES ${size})
  endif()
  add_custom_target(${name} ALL DEPENDS ${files})
  set_target_properties(${name} PROPERTIES KW_MODULE_FILE ${out}.kwm)       # for EXPORTS_FOR
  set_property(GLOBAL APPEND PROPERTY KW_MODULES ${name})
endfunction()
