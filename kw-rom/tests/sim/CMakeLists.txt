# Simulator tests: the machine code of this build (rom.elf) runs on the instruction simulator tests/m0sim with models of
# the devices (devices.py). Only for a Cortex-M0: the simulator knows no other CPU.
#
# Each test is a script of this directory, started as
#     python3 <script> <rom.elf> <numbers.txt> <image.bin>
# It prints one line per case (S1, S2, ...) and ends with exit code 0 when none failed.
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

# --- numbers of a chip and a board, by the C preprocessor, so that no script repeats a number of chip.h or board.h ---
set(names KW_CHIP_ID KW_ROM_VERSION KW_CHIP_CPU_ACCEPT KW_CHIP_ROM_BASE KW_CHIP_ROM_SIZE KW_CHIP_CODE_BASE
    KW_CHIP_CODE_SIZE KW_CHIP_DATA_BASE KW_CHIP_DATA_SIZE KW_CHIP_CORES KW_CHIP_VECTOR_RELAY KW_CHIP_COREID_ADDR
    KW_CHIP_RESET_HZ KW_CHIP_EMMC_BASE KW_CHIP_EMMC_FIFO KW_CHIP_EMMC_PWR KW_CHIP_EMMC_POWER_MS KW_CHIP_SPI_BASE
    KW_CHIP_UART_BASE KW_CHIP_ERRATUM_EMMC_RESET_TWICE KW_ROM_EMMC KW_ROM_NOR KW_ROM_STREAM KW_EMMC_HOST_DW
    KW_EMMC_HOST_SDHCI)
set(text "#include <chip.h>\n#include <board.h>\n\"board_media\" board_media()\n")
foreach(name IN LISTS names)
    string(APPEND text "\"${name}\" ${name}\n")
endforeach()

# The directories of the chip and the board follow, bases first: each may hold a sim.py (class Numbers of devices.py).
function(kw_numbers output define headers)      # then the include path of chip and board
    set(levels "${ARGN}")
    list(REMOVE_ITEM levels "${PROJECT_SOURCE_DIR}/src")
    list(REVERSE levels)
    foreach(dir IN LISTS levels)
        string(APPEND text "\"level\" \"${dir}\"\n")
    endforeach()
    file(CONFIGURE OUTPUT "${output}.in" CONTENT "${text}" @ONLY)
    list(TRANSFORM ARGN PREPEND "-I" OUTPUT_VARIABLE path)
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_C_COMPILER}" -E -P -x assembler-with-cpp ${path} "-D${define}=1" "${output}.in" -o "${output}"
        DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/${output}.in" ${headers}
        COMMENT "Reading the numbers of chip and board" VERBATIM)
    add_custom_target("${output}_made" ALL DEPENDS "${output}")
endfunction()

# --- further ROMs for comparison, with the flags of the target "rom" ---
function(kw_other_rom name linker_script)
    cmake_parse_arguments(PARSE_ARGV 2 arg "" "DEFINE" "INCLUDES;SOURCES")
    add_executable(${name} "${KW_START}" ${arg_SOURCES})
    get_target_property(options rom COMPILE_OPTIONS)
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${name}.elf SUFFIX "" COMPILE_OPTIONS "${options}"
        LINK_DEPENDS "${linker_script}" C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(${name} PRIVATE ${arg_INCLUDES})
    target_compile_definitions(${name} PRIVATE $<$<COMPILE_LANGUAGE:C>:${arg_DEFINE}>)
    target_link_options(${name} PRIVATE ${KW_CPU_FLAGS} -nostdlib -Wl,--gc-sections -Wl,--build-id=none
        -Wl,--fatal-warnings -T "${linker_script}")
endfunction()

# kw_variant(<name> <chip> <board>): rom_<name>.elf and numbers_<name>.txt of another pair, for example of the base.
function(kw_variant name chip board)
    kw_chain(V "${chip}" "${board}")
    kw_numbers("numbers_${name}.txt" "${V_DEFINES}" "${V_HEADERS}" ${V_INCLUDES})
    list(TRANSFORM V_INCLUDES PREPEND "-I" OUTPUT_VARIABLE path)
    set(script "${CMAKE_CURRENT_BINARY_DIR}/rom_${name}.ld")
    add_custom_command(OUTPUT "${script}"
        COMMAND "${CMAKE_C_COMPILER}" -E -P -x assembler-with-cpp ${path} "${PROJECT_SOURCE_DIR}/src/${V_ARCH}/rom.ld"
                -o "${script}"
        DEPENDS "${PROJECT_SOURCE_DIR}/src/${V_ARCH}/rom.ld" ${V_HEADERS}
        COMMENT "Preprocessing rom_${name}.ld" VERBATIM)
    add_custom_target("rom_${name}_ld" DEPENDS "${script}")
    kw_other_rom("rom_${name}" "${script}" INCLUDES ${V_INCLUDES} SOURCES ${V_C_SOURCES} DEFINE ${V_DEFINES})
    add_dependencies("rom_${name}" "rom_${name}_ld")
endfunction()

# --- the tests ---
function(kw_sim_test name script rom numbers)   # then further arguments of the script
    add_test(NAME sim.${name} COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/${script}.py" "$<TARGET_FILE:${rom}>"
        "${CMAKE_CURRENT_BINARY_DIR}/${numbers}" "${CMAKE_CURRENT_BINARY_DIR}/image.bin" ${ARGN})
    set_tests_properties(sim.${name} PROPERTIES TIMEOUT 900)       # they take seconds, on a busy computer more
endfunction()

# The simulator itself.
add_executable(selftest ../m0sim/selftest.S)
set_target_properties(selftest PROPERTIES OUTPUT_NAME selftest.elf SUFFIX "")
target_link_options(selftest PRIVATE -mcpu=cortex-m0 -nostdlib -Wl,--build-id=none -Wl,-e,start
    -Wl,--section-start=.vectors=0 -Wl,-Ttext=0x100)
add_test(NAME sim.selftest COMMAND ${KW_PYTHON} "${CMAKE_CURRENT_SOURCE_DIR}/../m0sim/selftest.py"
    "$<TARGET_FILE:selftest>")

# The ROM of this build.
kw_numbers(numbers.txt "${KW_DEFINES}" "${KW_HEADERS}" ${KW_INCLUDES})
kw_sim_test(boot test_boot rom numbers.txt)             # S1, S4, S5, S7, S8
kw_sim_test(cores test_cores rom numbers.txt)           # S2
kw_sim_test(relay test_relay rom numbers.txt)           # S3
kw_sim_test(stream test_stream rom numbers.txt)         # S6
kw_sim_test(time test_time rom numbers.txt)             # S9

# The ROM of this build plus a watchdog (wdt/hooks.h): the reference chips have none.
kw_other_rom(rom_wdt "${KW_LINKER_SCRIPT}" INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/wdt" ${KW_INCLUDES}
    SOURCES ${KW_C_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/wdt/hooks.c" DEFINE ${KW_DEFINES})
add_dependencies(rom_wdt rom_ld)
kw_sim_test(wdt test_wdt rom_wdt numbers.txt)           # S10

# The ROM of this build with a RAM guard that leaves a mark (guard/start.inc): the reference chips need none.
kw_other_rom(rom_guard "${KW_LINKER_SCRIPT}" INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/guard" ${KW_INCLUDES}
    SOURCES ${KW_C_SOURCES} DEFINE ${KW_DEFINES})
add_dependencies(rom_guard rom_ld)
kw_sim_test(guard test_guard rom_guard numbers.txt)     # S11

# A derived chip or silicon revision against the chip it is derived from, on the same board.
function(kw_base_of_chip result)
    set(KW_CHIP_BASE "")
    include("${PROJECT_SOURCE_DIR}/chips/${KW_CHIP}/chip.cmake")
    set(${result} "${KW_CHIP_BASE}" PARENT_SCOPE)
endfunction()
kw_base_of_chip(base)
if(base)
    kw_variant(base "${base}" "${KW_BOARD}")
    kw_sim_test(derivative test_derivative rom numbers.txt "$<TARGET_FILE:rom_base>"
        "${CMAKE_CURRENT_BINARY_DIR}/numbers_base.txt" "${CMAKE_OBJDUMP}")
endif()

# A derived board may leave out devices of the chip: the chip is also started on the board's base.
file(STRINGS "${PROJECT_SOURCE_DIR}/boards/${KW_BOARD}/board.h" line REGEX "^#include \"\\.\\./[^/]+/board\\.h\"")
if(line MATCHES "\"\\.\\./([^/]+)/board\\.h\"")
    kw_variant(full "${KW_CHIP}" "${CMAKE_MATCH_1}")
    kw_sim_test(base_board test_boot rom_full numbers_full.txt)
endif()
