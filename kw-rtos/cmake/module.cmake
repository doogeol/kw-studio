# Loadable modules: the export step of a firmware image, its module SDK, and kw_add_module().
# 로드 가능한 모듈을 위한 펌웨어 이미지의 내보내기 단계, 모듈 SDK와 kw_add_module()이다.
#
# The build tree includes this file, and every SDK directory holds a copy of it. A project outside the tree
# needs only the SDK and a toolchain file:
#   include(<sdk>/module.cmake)
#   kw_add_module(my_driver SDK <sdk> SOURCES my_driver.c)
# 빌드 트리는 이 파일을 포함하고 모든 SDK 디렉터리에 사본을 둔다. 외부 프로젝트는 SDK와 툴체인 파일만 있으면 된다.
# include(<sdk>/module.cmake) 뒤에 kw_add_module(my_driver SDK <sdk> SOURCES my_driver.c)를 쓴다.

if(NOT KW_PYTHON)
  set(KW_PYTHON python3)
endif()

# kw_image_exports(<image> <dir> "<groups>" "<modules>" <objects-var>)
# 호출 형식은 kw_image_exports(<image> <dir> "<groups>" "<modules>" <objects-var>)다.
#
# Called by kw_add_image() of an image with EXPORTS. The build writes <dir>/cflags.txt (the exact C compile line of the
# image, one argument per line), <dir>/sources.txt (the sources of its set, one per line) and <dir>/drivers.txt (those
# that a binding names: no export line may stand there).
# <groups>: the words of EXPORTS; <modules>: the targets of EXPORTS_FOR, or empty.
# Two commands, so that the build graph has no cycle: "exports" makes keys, SDK and exports.json from the sources, and
# the modules are built from the keys; "table" makes kw_exports.c from exports.json and, with EXPORTS_FOR, from the
# finished module files. Appends the object of the table to <objects-var> and creates the target <image>.sdk: <dir>/sdk/, all that a module build needs.
# EXPORTS를 쓰는 이미지의 kw_add_image()가 호출한다. 빌드가 <dir>/cflags.txt(이미지의 정확한 C 컴파일 명령줄, 한 줄에 인자 하나),
# <dir>/sources.txt(집합의 소스, 한 줄에 하나), <dir>/drivers.txt(바인딩에 지정된 소스, 내보내기 행 금지)를 쓴다. <groups>는
# EXPORTS의 단어들이고 <modules>는 EXPORTS_FOR 타깃이거나 빈 값이다. 빌드 그래프에 순환이 생기지 않게 명령을 둘로 나눈다.
# "exports"는 소스에서 키, SDK, exports.json을 만들고 키로 모듈을 빌드한다. "table"은 exports.json과 EXPORTS_FOR를 쓸 경우 완성된
# 모듈 파일에서 kw_exports.c를 만든다. 테이블의 오브젝트를 <objects-var>에 추가하고 모듈 빌드에 필요한 모든 것이 들어 있는
# <dir>/sdk/용 <image>.sdk 타깃을 만든다.
function(kw_image_exports image dir groups modules objects_var)
  get_property(flags GLOBAL PROPERTY KW_SET_${image}_FLAGS)
  get_property(includes GLOBAL PROPERTY KW_SET_${image}_INCLUDES)
  set(sdk ${dir}/sdk)
  set(scripts ${KW_ROOT}/scripts)
  get_property(files GLOBAL PROPERTY KW_SET_${image}_SOURCES)     # sources.txt comes with the build files only
      # sources.txt는 빌드 파일과 함께만 생성된다.

  # 1. the keys. They are written only when they change, so that modules are not rebuilt for nothing;
  #    they are BYPRODUCTS because the Makefile generator touches every OUTPUT.
  # The SDK gets three directories as a whole (step 2): the public headers, the generated public headers and
  # the header directory of the architecture. The export step adds every other header that the headers of
  # the KW_EXPORT_HEADER lines include (application, C library, third party). The directories of chips and boards stay
  # out: no key covers what a module would compile in from there.
  # 1. 키는 불필요하게 모듈을 다시 빌드하지 않도록 값이 바뀔 때만 쓴다. Makefile 생성기가 모든 OUTPUT의 시간을 갱신하므로
  # BYPRODUCTS로 둔다. SDK에는 공개 헤더, 생성된 공개 헤더, 아키텍처 헤더의 디렉터리 세 개를 통째로 넣는다(2단계). 내보내기
  # 단계에서 KW_EXPORT_HEADER 행의 헤더들이 포함하는 나머지 헤더(애플리케이션, C 라이브러리, 외부 라이브러리)도 추가한다. 칩과
  # 보드 디렉터리에서 모듈에 컴파일해 넣는 내용은 어떤 키에도 반영되지 않아 제외한다.
  set(roots ${KW_ROOT}/include ${CMAKE_BINARY_DIR}/gen/include ${KW_ROOT}/arch/${KW_ARCH}/include)
  set(options --cc ${CMAKE_C_COMPILER} --cflags-file ${dir}/cflags.txt --sdk-include ${sdk}/include)
  foreach(skip ${roots} ${dir} ${KW_SOC_DIRS} ${KW_BOARD_DIRS})
    list(APPEND options --sdk-skip ${skip})
  endforeach()
  foreach(root ${KW_ROOTS})
    list(APPEND options --sdk-skip ${root}/soc --sdk-skip ${root}/boards)
  endforeach()
  if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU")            # only GCC describes the declarations
                                                        # GCC만 선언 정보를 제공한다.
    set(options --cc ${CMAKE_C_COMPILER} --cflags-file ${dir}/cflags.txt --no-digest)
  endif()
  # The baseline of the board, or else of the nearest board it is derived from (KW_BOARD_DIRS of the top-level
  # file: the directories of the board and of its bases, the board first). A base with another CPU kind has
  # nothing to say: its module files do not load here anyway.
  # 보드의 기준값을 쓰고 없으면 가장 가까운 기반 보드의 값을 쓴다. 최상위 파일의 KW_BOARD_DIRS에 보드부터 기반 순으로 디렉터리가
  # 있다. CPU 종류가 다른 기반의 모듈은 어차피 여기서 로드되지 않으므로 제외한다.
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
  # 의존성 파일에 검사 코드의 공개 헤더와 스캔한 모든 헤더를 내부용까지 포함해 기록한다. 어느 헤더든 옵션 검사 변경으로 행이
  # 켜지거나 꺼질 수 있다.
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
  # 2. SDK는 디렉터리 밖의 내용이 모듈 빌드에 섞이지 않도록 사본을 쓴다.
  set(copies kw_autoconf.h=${dir}/kw_autoconf.h devicetree_facts.h=${dir}/gen/devicetree_facts.h
             module.cmake=${KW_ROOT}/cmake/module.cmake)
  foreach(file kwmod.py kwid.py kwelf.py kwmod.ld)
    list(APPEND copies ${file}=${scripts}/${file})
  endforeach()
  foreach(root ${roots})                               # whole directories, see above
                                                       # 위에서 설명한 디렉터리 전체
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
  # 이미지 플래그에서 경로, 링크 시간 최적화, 강제 포함 헤더를 뺀다. kw_add_module()이 설정 중에 읽으므로 지금 쓴다.
  set(module_flags ${flags})
  list(FILTER module_flags EXCLUDE REGEX "^(-include|/.*|-f[a-z]+-prefix-map=.*|-flto.*)$")
  list(JOIN module_flags "\n" text)
  file(CONFIGURE OUTPUT ${sdk}/cflags.txt CONTENT "${text}\n" @ONLY)
  add_custom_target(${image}.sdk ALL DEPENDS ${dir}/exports.json ${outputs})

  # 3. the table: the chosen groups; with EXPORTS_FOR only the keys that these module files import. The modules are
  #    declared behind the image, so where their files are is known when the build files are written.
  # 3. 선택한 그룹의 테이블이다. EXPORTS_FOR를 쓰면 이 모듈 파일들이 가져오는 키만 넣는다. 모듈은 이미지 뒤에서 선언하므로 빌드
  # 파일을 쓸 때 파일 위치를 알 수 있다.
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
  # 4. 테이블 오브젝트는 이미지 플래그를 쓰되 링커가 참조를 볼 수 있도록 LTO는 절대 쓰지 않는다.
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
# 모듈은 kw_add_module(<name> FIRMWARE <image> | SDK <directory> SOURCES <file>... [INCLUDES <directory>...] [KIND <driver|app>]
# [STACK <bytes>] [PRIO <n>] [VERSION <n>])로 추가한다.
#
# Target <name> (part of all): ${CMAKE_CURRENT_BINARY_DIR}/<name>.kwm, <name>.elf, <name>.map.
# FIRMWARE: an image of this build with EXPORTS. SDK: the sdk directory of any firmware build.
# KIND app: a program with a plain main(); its name is <name>, STACK is mandatory, PRIO defaults to the
# firmware's KW_CFG_MOD_APP_PRIO, VERSION to 0. Without KIND (or KIND driver) the source holds KW_MODULE() or
# KW_APP(), which says all this itself.
# INCLUDES: where the module has headers of its own, besides the directory of the source; the headers of the SDK come first.
# all에 포함되는 <name> 타깃은 ${CMAKE_CURRENT_BINARY_DIR}/<name>.kwm, <name>.elf, <name>.map을 만든다. FIRMWARE는 이 빌드에서
# EXPORTS를 쓰는 이미지다. SDK는 임의의 펌웨어 빌드의 sdk 디렉터리다. KIND app은 일반 main()이 있는 프로그램이다. 이름은
# <name>이며 STACK은 필수다. PRIO 기본값은 펌웨어의 KW_CFG_MOD_APP_PRIO, VERSION은 0이다. KIND가 없거나 KIND driver이면 소스의
# KW_MODULE() 또는 KW_APP()이 이 정보를 직접 지정한다. INCLUDES는 소스 디렉터리 외에 모듈 자체 헤더가 있는 곳이다. SDK 헤더가
# 우선한다.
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
    # CMake 설정 중 둘 다 읽으므로 SDK를 같은 위치에서 갱신하면 프로젝트가 다시 설정된다.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${sdk}/exports.keys ${sdk}/cflags.txt)
  endif()
  if(NOT cpu MATCHES "^rv32" AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 10.3)
    message(FATAL_ERROR "kw_add_module(${name}): ${CMAKE_C_COMPILER} is GCC ${CMAKE_C_COMPILER_VERSION}, which is too old: a module "
                        "needs arm-none-eabi-gcc 10.3 or later")
  endif()
  file(STRINGS ${sdk}/cflags.txt flags)

  # A module is one relocatable block: no sections per function (they only add padding), addresses in whole
  # 32-bit words (Arm) or formed PC-relatively (RISC-V), no linker relaxation.
  # 모듈은 재배치 가능한 단일 블록이다. 패딩만 늘리는 함수별 섹션은 두지 않는다. 주소는 32비트 워드 전체(Arm) 또는 PC 상대
  # 방식(RISC-V)으로 표현하며 링커 완화 최적화는 하지 않는다.
  set(compile -DKW_MODULE_BUILD=1 -fno-function-sections -fno-data-sections -fno-common -fno-pic
              -fno-unwind-tables -fno-asynchronous-unwind-tables)
  set(link -nostdlib -nostartfiles -Wl,-q -Wl,-e,0 -Wl,-T${sdk}/kwmod.ld
           -Wl,--fatal-warnings)
  if(cpu MATCHES "^rv32")
    list(APPEND compile -mcmodel=medany -mno-relax -msmall-data-limit=0)
    list(APPEND link -Wl,--no-relax)
  else()
    list(APPEND compile -mlong-calls -mword-relocations)       # the address of an import is a literal of its caller
                                                               # 가져온 심볼의 주소는 호출자의 리터럴이다.
  endif()
  # Headers come from the SDK and, for <stdint.h> and its like, from the compiler. Those of a C library that lies beside the
  # compiler describe functions and types that the firmware does not have.
  # 헤더는 SDK에서 가져오고 <stdint.h> 등은 컴파일러에서 가져온다. 컴파일러 옆 C 라이브러리의 헤더에는 펌웨어에 없는 함수와 형식이
  # 있다.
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
    # 먼저 지운다: 아래 단계가 실패할 수 있는데, Ninja는 이전 빌드의 결과물을 그대로 둔다.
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
  # 트리 안에서는 이미지와 같은 검사를 수행한다(scripts/kwlint.py, scripts/kwsize.py).
  if(DEFINED KW_CPU_ISA AND EXISTS "${KW_ROOT}/scripts/kwlint.py")
    set(tool ${KW_PYTHON} -B ${KW_ROOT}/scripts)
    set(budgets ${KW_BUDGETS})                         # of the board and of its bases
                                                       # 보드와 기반 보드의 것
    set(size ${out}.size.json)
    if(A_FIRMWARE)                                     # the size table finds it beside the report of the image
                                                       # 크기 표는 이미지 보고서 옆에서 찾는다.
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
      # EXPORTS_FOR용
  set_property(GLOBAL APPEND PROPERTY KW_MODULES ${name})
endfunction()
