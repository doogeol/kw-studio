# kw-bl1: the second boot stage. One file describes the whole build.
# kw-bl1은 두 번째 부팅 단계다. 이 파일 하나에 전체 빌드를 정의한다.
#
# With a cross toolchain file (cmake/toolchain/arm-none-eabi.cmake, riscv.cmake) it builds BL1 for one board:
#   bl1.elf, bl1.map, bl1.lst    linked image, linker map, listing
#   bl1.bin, bl1.img             the bare bytes, and the file for slot 1 and slot 2; written only after every check passed
#   gen/                         what scripts/kwdtgen.py made of the devicetree of the board
# Without one it builds and runs the tests of the build machine.
# 크로스 툴체인 파일(cmake/toolchain/arm-none-eabi.cmake, riscv.cmake)을 지정하면 보드 하나의 BL1을 빌드한다. bl1.elf, bl1.map,
# bl1.lst는 각각 링크한 이미지, 링커 맵, 리스팅이다. bl1.bin은 원시 바이트이고 bl1.img는 slot 1과 slot 2에 쓸 파일이다. 둘 다 모든
# 검사를 통과한 뒤에만 만든다. gen/에는 scripts/kwdtgen.py가 보드의 devicetree에서 생성한 파일을 둔다. 툴체인 파일이 없으면 빌드
# 머신용 테스트를 빌드하고 실행한다.
cmake_minimum_required(VERSION 3.21)
project(kw_bl1 NONE)

set(KW_BOARD "" CACHE STRING "board: a directory of boards/; it names its chip")
set(KW_SIZE_BUDGET 8192 CACHE STRING "largest image in bytes, code and constants and data")
set(KW_BL1_PACK_ARGS "" CACHE STRING "more arguments for scripts/bl1img.py pack, e.g. --min-rom 2;--stamp 7")

if(CMAKE_SYSTEM_NAME STREQUAL "Generic" AND NOT KW_CROSS_GCC)
  message(STATUS "not built: no ${KW_CROSS_NAME} on this machine")
  add_custom_target(not_built ALL COMMAND ${CMAKE_COMMAND} -E echo "not built: no ${KW_CROSS_NAME} on this machine")
  return()
endif()

enable_language(C)
# Compilers from 2021 on; README.md says which ones are tested, scripts/toolchains.py runs them all. For the CPUs that are built:
# the RISC-V files are a draft without a tested compiler.
# 2021년 이후의 컴파일러를 쓴다. README.md에 테스트한 목록이 있고 scripts/toolchains.py가 모두 실행한다. 실제 빌드하는 CPU에
# 해당하는 설명이다. RISC-V 파일은 테스트한 컴파일러가 없는 초안이다.
set(KW_OLDEST_GCC 10.3)
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm" AND CMAKE_SYSTEM_NAME STREQUAL "Generic" AND
   CMAKE_C_COMPILER_VERSION VERSION_LESS KW_OLDEST_GCC)
  message(FATAL_ERROR "kw-bl1 needs arm-none-eabi-gcc ${KW_OLDEST_GCC} or later, this one is ${CMAKE_C_COMPILER_VERSION}: "
    "${CMAKE_C_COMPILER}. Put the bin directory of a newer toolchain first in PATH and use a new build directory.")
endif()
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(KW_PYTHON ${Python3_EXECUTABLE} -B)         # -B: no __pycache__ in the source tree
                                                # -B로 소스 트리에 __pycache__를 만들지 않는다.
include(cmake/kw_chain.cmake)
include(cmake/kw_dts.cmake)
enable_testing()

set(KW_BL1_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(KW_WARNINGS -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes)

# kw_sources(<out> <gen-dir>): the C sources of BL1 for the tree of kw_chain(<out> ...) and kw_dts(<out> <gen-dir> ...), as
# <out>_ALL_SOURCES, in the order in which they are linked: boot flow, stream, library, common code of the device classes,
# drivers, chip, board, device objects. The drivers are those of the devices the board enables, and without a recovery UART
# there is no stream. The host tests compile the same list.
# kw_sources(<out> <gen-dir>)는 kw_chain(<out> ...)과 kw_dts(<out> <gen-dir> ...)이 만든 트리의 BL1 C 소스를 <out>_ALL_SOURCES에
# 링크 순서로 담는다. 부팅 흐름, 스트림, 라이브러리, 장치 클래스 공통 코드, 드라이버, 칩, 보드, 장치 객체 순이다. 보드가 켠 장치의
# 드라이버만 쓰고 복구 UART가 없으면 스트림도 없다. 호스트 테스트도 같은 목록을 컴파일한다.
function(kw_sources out gen)
  set(own subsys/boot/bl1_main.c subsys/boot/bl1_image.c subsys/boot/bl1_policy.c subsys/storage/bl1_medium.c)
  if(${out}_DT_BOOT_STREAM)
    list(APPEND own subsys/stream/stream.c)
  endif()
  list(APPEND own lib/utils/kw_crc.c lib/utils/kw_delay.c lib/libc/string.c ${${out}_DT_CLASS_SOURCES} ${${out}_DT_DRIVER_SOURCES})
  list(TRANSFORM own PREPEND ${KW_BL1_DIR}/)
  list(APPEND own ${${out}_SOURCES} ${gen}/devicetree_generated.c)
  set_property(SOURCE ${own} APPEND PROPERTY OBJECT_DEPENDS ${${out}_DT_LEVELS})
  set(${out}_ALL_SOURCES ${own} PARENT_SCOPE)
endfunction()

# Rules of the sources: names, includes, storage commands. Cheap, so it runs in every build.
# 소스의 이름, include, 저장장치 명령 규칙을 검사한다. 비용이 작아 빌드할 때마다 실행한다.
add_custom_target(check_names ALL COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_names.py VERBATIM)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Generic")
  add_subdirectory(tests/tools)
  add_subdirectory(tests/devicetree)
  add_subdirectory(tests)
  return()
endif()

# ---- BL1 for one board ----
# 보드 하나의 BL1
enable_language(ASM)
kw_chain(KW ${KW_BOARD})
set(KW_GEN ${CMAKE_BINARY_DIR}/gen)
kw_dts(KW ${KW_GEN})
kw_sources(KW ${KW_GEN})

# kw_compile_flags(<target> <prefix> <gen-dir>): the fixed flags of BL1 and the tree that kw_chain() and kw_dts() left under
# <prefix>.
# kw_compile_flags(<target> <prefix> <gen-dir>)는 BL1의 고정 플래그와 kw_chain(), kw_dts()가 <prefix> 아래에 남긴 트리를 사용한다.
function(kw_compile_flags target prefix gen)
  if(${prefix}_ARCH STREQUAL "arm")
    set(cpu -mcpu=${${prefix}_CPU} -mthumb -mfloat-abi=soft)
  else()                                        # gp is never set up: nothing may be addressed through it
                                                # gp를 설정하지 않으므로 어떤 주소도 gp로 참조하면 안 된다.
    set(cpu -march=${${prefix}_CPU} -mabi=ilp32 -msmall-data-limit=0 -mno-relax)
  endif()
  target_include_directories(${target} PRIVATE ${gen} ${${prefix}_INCLUDES})
  target_compile_definitions(${target} PRIVATE ${${prefix}_CONFIG})
  target_compile_options(${target} PRIVATE ${cpu}
    $<$<COMPILE_LANGUAGE:C>:-std=c11 -Os -ffreestanding -ffunction-sections -fdata-sections
      -fno-tree-loop-distribute-patterns -fno-common ${KW_WARNINGS}>)
  set(KW_CPU_FLAGS ${cpu} PARENT_SCOPE)
endfunction()

if(KW_ARCH STREQUAL "riscv")
  set(KW_START arch/riscv/kw_rv_start.S)
else()
  set(KW_START arch/arm/kw_arm_start.S)
endif()
set_property(SOURCE ${KW_START} APPEND PROPERTY OBJECT_DEPENDS ${KW_DT_LEVELS})
add_executable(bl1 ${KW_START} ${KW_ALL_SOURCES})
kw_compile_flags(bl1 KW ${KW_GEN})
set_target_properties(bl1 PROPERTIES SUFFIX .elf)
add_dependencies(bl1 check_names)

# The preprocessor with the include path and the options of BL1, for the files that are no C.
# C가 아닌 파일에 사용할 전처리기다. BL1의 include 경로와 옵션을 적용한다.
set(KW_CPP ${KW_GEN} ${KW_INCLUDES})
list(TRANSFORM KW_CPP PREPEND -I)
list(TRANSFORM KW_CONFIG PREPEND -D OUTPUT_VARIABLE KW_CONFIG_FLAGS)
set(KW_CPP ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} -E -P -x c ${KW_CPP} ${KW_CONFIG_FLAGS})

# The linker script with the numbers of the board.
# 보드의 수치를 반영한 링커 스크립트
add_custom_command(OUTPUT bl1.ld
  COMMAND ${KW_CPP} -MD -MT bl1.ld -MF bl1.ld.d ${KW_BL1_DIR}/arch/${KW_ARCH}/bl1.ld.in -o bl1.ld
  DEPENDS arch/${KW_ARCH}/bl1.ld.in ${KW_DT_LEVELS} DEPFILE bl1.ld.d VERBATIM)
add_custom_target(bl1_ld DEPENDS bl1.ld)
add_dependencies(bl1 bl1_ld)
set_target_properties(bl1 PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/bl1.ld)
# The loader area holds code and data that is written, so its segment is writable and executable on purpose. GNU ld warns about
# that since 2.39 and knows the option against it since then; an older one stops at the option.
# 로더 영역에는 코드와 쓰기 가능한 데이터가 함께 있어 이 세그먼트에 쓰기와 실행을 모두 허용한다. GNU ld는 2.39부터 경고를 내고
# 경고를 끄는 옵션도 지원한다. 이전 버전은 이 옵션을 만나면 멈춘다.
execute_process(COMMAND ${CMAKE_C_COMPILER} -nostdlib -Wl,--help OUTPUT_VARIABLE ld_help ERROR_QUIET)
set(KW_LD_RWX "")
if(ld_help MATCHES "--no-warn-rwx-segments")
  set(KW_LD_RWX -Wl,--no-warn-rwx-segments)
endif()
target_link_options(bl1 PRIVATE ${KW_CPU_FLAGS} -nostdlib -T ${CMAKE_CURRENT_BINARY_DIR}/bl1.ld -Wl,--gc-sections
  -Wl,--build-id=none ${KW_LD_RWX} -Wl,--fatal-warnings -Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/bl1.map)
if(KW_ARCH STREQUAL "riscv")
  target_link_options(bl1 PRIVATE -Wl,-melf32lriscv -Wl,--no-relax)
endif()
# A new bl1.elf makes the old image worthless: if a check of it fails, no bl1.img stays behind.
# 새 bl1.elf가 생기면 이전 이미지는 쓸모없다. 검사에 실패하면 bl1.img가 남지 않게 한다.
add_custom_command(TARGET bl1 POST_BUILD COMMAND ${CMAKE_COMMAND} -E rm -f bl1.bin bl1.img bl1.checked VERBATIM)

# Checks of the linked image: size against the budget of every part, instructions BL1 must not contain.
# 링크한 이미지에서 각 부분의 크기가 할당량을 넘는지, BL1에 들어가면 안 되는 명령어가 있는지 확인한다.
if(KW_ARCH STREQUAL "riscv")
  set(KW_INSN rv32)
elseif(KW_CPU MATCHES "^cortex-m0")
  set(KW_INSN v6m)
else()
  set(KW_INSN v7m)
endif()
add_custom_command(OUTPUT bl1.checked
  COMMAND ${CMAKE_COMMAND} -E rm -f bl1.bin bl1.img
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_size.py bl1.map --gate ${KW_SIZE_BUDGET}
          --budget ${KW_BL1_DIR}/scripts/budget.txt
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/check_insn.py $<TARGET_FILE:bl1> --arch ${KW_INSN}
  COMMAND ${CMAKE_COMMAND} -E touch bl1.checked
  DEPENDS bl1 scripts/check_size.py scripts/budget.txt scripts/check_insn.py scripts/bl1img.py VERBATIM)

# The packed image. Its header comes from the devicetree and the options, expanded by the compiler, never from a second list.
# 패키징한 이미지다. 헤더는 컴파일러가 펼친 devicetree와 옵션에서 만들며 별도 목록을 쓰지 않는다.
add_custom_command(OUTPUT imgargs.txt
  COMMAND ${KW_CPP} -MD -MT imgargs.txt -MF imgargs.d ${KW_BL1_DIR}/scripts/imgargs.in -o imgargs.txt
  DEPENDS scripts/imgargs.in ${KW_DT_LEVELS} DEPFILE imgargs.d VERBATIM)
add_custom_command(OUTPUT bl1.img bl1.bin bl1.lst
  COMMAND ${KW_CROSS_OBJCOPY} -O binary $<TARGET_FILE:bl1> bl1.bin
  COMMAND ${KW_CROSS_OBJDUMP} -d -t $<TARGET_FILE:bl1> > bl1.lst
  COMMAND ${KW_PYTHON} ${KW_BL1_DIR}/scripts/bl1img.py pack $<TARGET_FILE:bl1> -o bl1.img @imgargs.txt ${KW_BL1_PACK_ARGS}
  DEPENDS bl1 bl1.checked imgargs.txt scripts/bl1img.py VERBATIM)
add_custom_target(image ALL DEPENDS bl1.img)

add_subdirectory(tests/tools)
add_subdirectory(tests/emu)
add_subdirectory(tests/qemu)
