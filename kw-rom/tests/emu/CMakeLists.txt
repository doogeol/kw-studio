# Emulator tests: the machine code of this build (rom.elf) runs on the instruction-level emulator scripts/kwemu with models of
# the devices (devices.py). Only for a Cortex-M0: the emulator knows no other CPU.
#
# Each test is a script of this directory, started as
#     python3 <script> <rom.elf> <numbers.txt> <image.bin> --bus "<board> <test>"
# It prints one line per case (S1, S2, ...) and ends with exit code 0 when none failed. --bus: what the ROM does to the devices
# is compared with bus_golden.txt (class Bus of devices.py).
if(NOT KW_CPU STREQUAL "cortex-m0")
    return()
endif()

# --- image.bin: the program that the ROM loads in these tests; position independent, so it is not linked ---
add_library(image OBJECT image.S)
add_custom_command(OUTPUT image.bin
    COMMAND "${CMAKE_OBJCOPY}" -O binary -j .text "$<TARGET_OBJECTS:image>" image.bin
    DEPENDS image $<TARGET_OBJECTS:image>
    COMMENT "Test image" VERBATIM)
add_custom_target(sim_image ALL DEPENDS image.bin)

# --- numbers of one tree, by the C preprocessor, so that no script repeats a number of soc.dtsi or board.dts ---
set(always CHIP_ID ROM_VERSION CPU_ACCEPT ROM_BASE ROM_SIZE CODE_RAM_BASE CODE_RAM_SIZE DATA_RAM_BASE DATA_RAM_SIZE NUM_CPUS
    VECTOR_RELAY COREID_REG RESET_HZ BOOT_EMMC BOOT_NOR BOOT_STREAM)
set(sometimes EMMC0_BASE EMMC0_FIFO EMMC0_PWR EMMC0_POWER_MS SPI0_BASE SPI0_DIV UART0_BASE HAS_DW_MSHC HAS_DWCMSHC
    DW_MSHC_INPUT_HZ DWCMSHC_INPUT_HZ DW_MSHC_ERRATUM_RESET_TWICE DWCMSHC_ERRATUM_RESET_TWICE)        # depend on the devices of the board: 0 where they are absent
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
function(kw_sim_test name script rom numbers)   # then further arguments of the script
    add_test(NAME sim.${name} COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/${script}.py" "$<TARGET_FILE:${rom}>"
        "${CMAKE_CURRENT_BINARY_DIR}/${numbers}" "${CMAKE_CURRENT_BINARY_DIR}/image.bin" ${ARGN} --bus "${KW_BOARD} ${name}")
    set_tests_properties(sim.${name} PROPERTIES TIMEOUT 3000)      # wall clock: they take seconds, on a busy computer much more
endfunction()

# The emulator itself.
add_executable(selftest kwemu_selftest.S)
set_target_properties(selftest PROPERTIES OUTPUT_NAME selftest.elf SUFFIX "")
target_link_options(selftest PRIVATE -mcpu=cortex-m0 -nostdlib -Wl,--build-id=none -Wl,-e,start
    -Wl,--section-start=.vectors=0 -Wl,-Ttext=0x100)
add_test(NAME sim.selftest COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/test_kwemu.py" "$<TARGET_FILE:selftest>")

# The ROM of this build.
kw_numbers(numbers.txt KW)
kw_sim_test(boot test_boot rom numbers.txt)             # S1, S4, S5, S7, S8
kw_sim_test(cores test_cores rom numbers.txt)           # S2
kw_sim_test(relay test_relay rom numbers.txt)           # S3
kw_sim_test(stream test_stream rom numbers.txt)         # S6
kw_sim_test(time test_time rom numbers.txt)             # S9

# The ROM of this build plus a watchdog: wdt/ holds its driver, its binding and the overlay with its node. A watchdog of the
# board itself is switched off: what the test measures is how often the ROM calls the class, whatever the driver does.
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

# The ROM of this build with a RAM guard that leaves a mark (guard/kw_soc_asm.inc): the reference chips need none.
kw_other_rom(rom_guard "${KW_LINKER_SCRIPT}" INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/guard" "${KW_GEN}" ${KW_INCLUDES}
    SOURCES ${KW_C_SOURCES})
add_dependencies(rom_guard rom_ld)
kw_sim_test(guard test_guard rom_guard numbers.txt)     # S11

# A derived chip or silicon revision against the SoC it is derived from, on the same board.
list(LENGTH KW_SOC_LEVELS n)
if(n GREATER 1)
    list(GET KW_SOC_LEVELS 1 base)
    kw_variant(base "${KW_BOARD}" "${base}")
    kw_sim_test(derivative test_derivative rom numbers.txt "$<TARGET_FILE:rom_base>"
        "${CMAKE_CURRENT_BINARY_DIR}/numbers_base.txt" "${CMAKE_OBJDUMP}")
endif()

# A derived board may leave out devices of the chip: the chip is also started on the base of the board, that is, of the nearest
# level with a board.dts of its own.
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
