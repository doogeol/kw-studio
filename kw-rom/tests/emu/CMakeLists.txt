# Emulator tests: the machine code of this build (rom.elf) runs on the instruction-level emulator scripts/kwemu with models of
# the devices (devices.py). Only for a Cortex-M0: the emulator knows no other CPU.
# 에뮬레이터 테스트는 이번 빌드의 기계어(rom.elf)를 명령어 수준 에뮬레이터 scripts/kwemu와 장치 모델(devices.py)에서 실행한다.
# 에뮬레이터가 다른 CPU를 지원하지 않아 Cortex-M0에서만 사용한다.
#
# Each test is a script of this directory, started as
#     python3 <script> <rom.elf> <numbers.txt> <image.bin> --bus "<board> <test>"
# It prints one line per case (S1, S2, ...) and ends with exit code 0 when none failed. --bus: what the ROM does to the devices
# is compared with bus_golden.txt (class Bus of devices.py).
# 각 테스트는 이 디렉터리의 스크립트로 python3 <script> <rom.elf> <numbers.txt> <image.bin> --bus "<board> <test>"로 실행한다.
# 사례(S1, S2, ...)마다 한 줄을 출력하고 실패가 없으면 종료 코드 0으로 끝난다. --bus는 ROM의 장치 동작을 bus_golden.txt와
# 대조한다(devices.py의 Bus 클래스).
if(NOT KW_CPU STREQUAL "cortex-m0")
    return()
endif()

# --- image.bin: the program that the ROM loads in these tests; position independent, so it is not linked ---
# image.bin은 이 테스트에서 ROM이 로드하는 프로그램이다. 위치 독립적이므로 링크하지 않는다.
add_library(image OBJECT image.S)
add_custom_command(OUTPUT image.bin
    COMMAND "${CMAKE_OBJCOPY}" -O binary -j .text "$<TARGET_OBJECTS:image>" image.bin
    DEPENDS image $<TARGET_OBJECTS:image>
    COMMENT "Test image" VERBATIM)
add_custom_target(sim_image ALL DEPENDS image.bin)

# --- numbers of one tree, by the C preprocessor, so that no script repeats a number of soc.dtsi or board.dts ---
# 스크립트에 soc.dtsi나 board.dts의 숫자를 중복해서 적지 않도록 C 전처리기로 트리 하나의 수치를 구한다
set(always CHIP_ID ROM_VERSION CPU_ACCEPT ROM_BASE ROM_SIZE CODE_RAM_BASE CODE_RAM_SIZE DATA_RAM_BASE DATA_RAM_SIZE NUM_CPUS
    VECTOR_RELAY COREID_REG RESET_HZ BOOT_EMMC BOOT_NOR BOOT_STREAM)
set(sometimes EMMC0_BASE EMMC0_FIFO EMMC0_PWR EMMC0_POWER_MS SPI0_BASE SPI0_DIV UART0_BASE HAS_DW_MSHC HAS_DWCMSHC
    DW_MSHC_INPUT_HZ DWCMSHC_INPUT_HZ DW_MSHC_ERRATUM_RESET_TWICE DWCMSHC_ERRATUM_RESET_TWICE)        # depend on the devices of the board: 0 where they are absent
        # 보드의 장치에 따라 달라지며 없으면 0이다
set(text "#include <devicetree_facts.h>\n#include <kw_board.h>\n")
string(APPEND text "#ifndef board_media\n#define board_media() KW_DT_BOOT_MEDIA\n#endif\n\"board_media\" board_media()\n")
foreach(name IN LISTS always)
    string(APPEND text "\"KW_DT_${name}\" KW_DT_${name}\n")
endforeach()
foreach(name IN LISTS sometimes)
    string(APPEND text "#ifndef KW_DT_${name}\n#define KW_DT_${name} 0\n#endif\n\"KW_DT_${name}\" KW_DT_${name}\n")
endforeach()

# kw_numbers(<file> <chain>): the numbers of that chain (kw_chain(), kw_dts()), whose generated files are in <chain>_GEN. The
# directories of SoC and board follow, bases first: each may hold a sim.py (class Numbers of devices.py).
# kw_numbers(<file> <chain>)는 해당 계층(kw_chain(), kw_dts())의 수치를 구한다. 생성 파일은 <chain>_GEN에 있다. 그 뒤에는 기반부터
# SoC와 보드의 디렉터리가 오며 각 디렉터리에 sim.py가 있을 수 있다(devices.py의 Numbers 클래스).
function(kw_numbers output chain)
    foreach(kind soc boards)
        set(levels ${${chain}_SOC_LEVELS})
        if(kind STREQUAL "boards")
            set(levels ${${chain}_BOARD_LEVELS})
        endif()
        list(REVERSE levels)
        foreach(level IN LISTS levels)
            string(APPEND text "\"level\" \"${PROJECT_SOURCE_DIR}/${kind}/${level}\"\n")
        endforeach()
    endforeach()
    file(CONFIGURE OUTPUT "${output}.in" CONTENT "${text}" @ONLY)
    set(path "${${chain}_GEN}" ${${chain}_INCLUDES})
    list(TRANSFORM path PREPEND "-I")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_C_COMPILER}" -E -P -x assembler-with-cpp ${path} "${output}.in" -MD -MT "${output}" -MF "${output}.d"
                -o "${output}"
        DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${output}.in" "${${chain}_GEN}/devicetree_facts.h" "${${chain}_GEN}/kw_levels.h"
        DEPFILE "${CMAKE_CURRENT_BINARY_DIR}/${output}.d"
        COMMENT "Reading the numbers of SoC and board" VERBATIM)
    add_custom_target("${output}_made" ALL DEPENDS "${output}")
endfunction()

# --- further ROMs for comparison, with the flags of the target "rom" ---
# 비교할 다른 ROM은 "rom" 대상의 플래그를 쓴다
function(kw_other_rom name linker_script)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "" "INCLUDES;SOURCES")
    add_executable(${name} "${KW_START}" ${arg_SOURCES})
    get_target_property(options rom COMPILE_OPTIONS)
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${name}.elf SUFFIX "" COMPILE_OPTIONS "${options}"
        LINK_DEPENDS "${linker_script}" C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(${name} PRIVATE ${arg_INCLUDES})
    target_link_options(${name} PRIVATE ${KW_CPU_FLAGS} -nostdlib -Wl,--gc-sections -Wl,--build-id=none
        -Wl,--fatal-warnings -T "${linker_script}")
endfunction()

# kw_variant(<name> <board> <soc>): rom_<name>.elf and numbers_<name>.txt of another pair, for example of the base.
# kw_variant(<name> <board> <soc>)는 기반 구성 같은 다른 조합의 rom_<name>.elf와 numbers_<name>.txt를 만든다.
function(kw_variant name board soc)
    kw_chain(V "${board}" "${soc}")
    kw_dts(V "${CMAKE_CURRENT_BINARY_DIR}/gen_${name}")
    kw_sources(sources V)
    kw_numbers("numbers_${name}.txt" V)
    kw_linker_script("rom_${name}" "${V_GEN}")
    kw_other_rom("rom_${name}" "${CMAKE_CURRENT_BINARY_DIR}/rom_${name}.ld" INCLUDES "${V_GEN}" ${V_INCLUDES} SOURCES ${sources})
    add_dependencies("rom_${name}" "rom_${name}_ld")
endfunction()

# --- the tests ---
# 테스트
function(kw_sim_test name script rom numbers)   # then further arguments of the script
                                                # 이어서 스크립트의 추가 인자를 받는다
    add_test(NAME sim.${name} COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/${script}.py" "$<TARGET_FILE:${rom}>"
        "${CMAKE_CURRENT_BINARY_DIR}/${numbers}" "${CMAKE_CURRENT_BINARY_DIR}/image.bin" ${ARGN} --bus "${KW_BOARD} ${name}")
    set_tests_properties(sim.${name} PROPERTIES TIMEOUT 3000)      # wall clock: they take seconds, on a busy computer much more
        # 실제 경과 시간이다. 보통 몇 초지만 컴퓨터가 바쁘면 훨씬 오래 걸린다.
endfunction()

# The emulator itself.
# 에뮬레이터 자체다.
add_executable(selftest kwemu_selftest.S)
set_target_properties(selftest PROPERTIES OUTPUT_NAME selftest.elf SUFFIX "")
target_link_options(selftest PRIVATE -mcpu=cortex-m0 -nostdlib -Wl,--build-id=none -Wl,-e,start
    -Wl,--section-start=.vectors=0 -Wl,-Ttext=0x100)
add_test(NAME sim.selftest COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_kwemu.py" "$<TARGET_FILE:selftest>")

# The ROM of this build.
# 이번 빌드의 ROM이다.
kw_numbers(numbers.txt KW)
if(KW_BOARD STREQUAL "direct_m0")
    # This board refuses every BL1. Exercise that contract with actual BL1s present.
    kw_sim_test(direct test_direct rom numbers.txt)
    return()
endif()
if(KW_BOARD STREQUAL "custom_m0")
    kw_sim_test(product test_product rom numbers.txt)
endif()
kw_sim_test(boot test_boot rom numbers.txt)             # S1, S4, S5, S7, S8
                                                        # 테스트 S1, S4, S5, S7, S8
kw_sim_test(cores test_cores rom numbers.txt)           # S2
                                                        # 테스트 S2
kw_sim_test(relay test_relay rom numbers.txt)           # S3
                                                        # 테스트 S3
kw_sim_test(stream test_stream rom numbers.txt)         # S6
                                                        # 테스트 S6
kw_sim_test(time test_time rom numbers.txt)             # S9
                                                        # 테스트 S9

# The ROM of this build plus a watchdog: wdt/ holds its driver, its binding and the overlay with its node. A watchdog of the
# board itself is switched off: what the test measures is how often the ROM calls the class, whatever the driver does.
# 이번 빌드의 ROM에 watchdog을 추가한다. wdt/에 드라이버, 바인딩과 노드가 있는 오버레이가 있다. 드라이버 동작과 무관하게 ROM의
# 클래스 호출 빈도를 측정하므로 보드 자체 watchdog은 끈다.
set(overlays wdt/wdt.overlay)
file(STRINGS "${KW_GEN}/devicetree_generated.h" role REGEX "define KW_DEV_WATCHDOG ")
if(role MATCHES "kw_dev_(.+)\\)" AND NOT CMAKE_MATCH_1 STREQUAL "absent")
    file(CONFIGURE OUTPUT wdt_off.overlay CONTENT "&${CMAKE_MATCH_1} { status = \"disabled\"; };\n" @ONLY)
    list(APPEND overlays "${CMAKE_CURRENT_BINARY_DIR}/wdt_off.overlay")
endif()
kw_chain(W "${KW_BOARD}")
kw_dts(W "${CMAKE_CURRENT_BINARY_DIR}/gen_wdt" OVERLAYS ${overlays} BINDINGS wdt/bindings)
kw_sources(sources W)
kw_other_rom(rom_wdt "${KW_LINKER_SCRIPT}" INCLUDES "${W_GEN}" ${W_INCLUDES} SOURCES ${sources})
add_dependencies(rom_wdt rom_ld)
kw_sim_test(wdt test_wdt rom_wdt numbers.txt)           # S10
                                                        # 테스트 S10

# The ROM of this build with a RAM guard that leaves a mark (guard/kw_soc_asm.inc): the reference chips need none.
# 이번 빌드의 ROM에 표시를 남기는 RAM 가드(guard/kw_soc_asm.inc)를 추가한다. 참조 칩에는 가드가 필요 없다.
kw_other_rom(rom_guard "${KW_LINKER_SCRIPT}" INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/guard" "${KW_GEN}" ${KW_INCLUDES}
    SOURCES ${KW_C_SOURCES})
add_dependencies(rom_guard rom_ld)
kw_sim_test(guard test_guard rom_guard numbers.txt)     # S11
                                                        # 테스트 S11

# A derived chip or silicon revision against the SoC it is derived from, on the same board.
# 같은 보드에서 파생 칩이나 실리콘 리비전을 기반 SoC와 비교한다.
list(LENGTH KW_SOC_LEVELS n)
if(n GREATER 1)
    list(GET KW_SOC_LEVELS 1 base)
    kw_variant(base "${KW_BOARD}" "${base}")
    kw_sim_test(derivative test_derivative rom numbers.txt "$<TARGET_FILE:rom_base>"
        "${CMAKE_CURRENT_BINARY_DIR}/numbers_base.txt" "${CMAKE_OBJDUMP}")
endif()

# A derived board may leave out devices of the chip: the chip is also started on the base of the board, that is, of the nearest
# level with a board.dts of its own.
# 파생 보드에서 칩의 장치를 뺄 수 있으므로 보드의 기반, 즉 자체 board.dts가 있는 가장 가까운 상위 단계에서도 칩을 시작한다.
set(levels ${KW_BOARD_LEVELS})
while(levels)
    list(POP_FRONT levels level)
    if(EXISTS "${PROJECT_SOURCE_DIR}/boards/${level}/board.dts")
        break()
    endif()
endwhile()
if(levels)
    list(GET levels 0 base)
    kw_variant(full "${base}" "${KW_SOC}")
    kw_sim_test(base_board test_boot rom_full numbers_full.txt)
endif()
