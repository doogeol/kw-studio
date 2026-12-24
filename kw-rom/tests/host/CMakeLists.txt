# Host tests: the unchanged C files of src/ run on this computer against models of the devices. KW_HOST_TEST sends every
# register access to host_rd() / host_wr() and every RAM address to host_ram() of the harness (src/rom.h, bus.c).
# Begin reading with harness.h.
#
# kw_host_rom(<name> <chip> <board> [ENV] [macro...]) makes the object library <name>: the C files of the ROM of that
# pair. ENV puts env/ in front of the include path: the hooks of chip and board and some of their numbers are then
# settings of the tests. What links the library gets include path and macros from it.
#
# kw_host_tests(<name> <library> <test>...) makes the program host_<name>: harness, models and all tests, compiled for
# that ROM; and one ctest "host.<name>.<test>" for each test that means something for it.
option(KW_HOST_SANITIZE "Host tests: address and undefined-behaviour sanitizers" ON)
set(sanitize "")
if(KW_HOST_SANITIZE)
    set(sanitize -fsanitize=address,undefined -fno-sanitize-recover=all)
endif()

function(kw_host_rom name chip board)
    cmake_parse_arguments(PARSE_ARGV 3 X "ENV" "" "")
    kw_chain(ROM "${chip}" "${board}")
    set(env "")
    if(X_ENV)
        set(env "${CMAKE_CURRENT_SOURCE_DIR}/env")
    endif()
    add_library(${name} OBJECT ${ROM_C_SOURCES})
    set_target_properties(${name} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(${name} PUBLIC ${env} ${ROM_INCLUDES})
    target_compile_definitions(${name} PUBLIC KW_HOST_TEST ${ROM_DEFINES} ${X_UNPARSED_ARGUMENTS})
    target_compile_options(${name} PUBLIC -g -O1 -fno-common ${KW_WARNINGS} ${sanitize})
    target_link_options(${name} PUBLIC ${sanitize})
endfunction()

# CRC and delay do not touch a register, so the harness must let their time go by: it wraps them (bus.c).
set_source_files_properties("${PROJECT_SOURCE_DIR}/src/rom_lib.c" PROPERTIES
    COMPILE_DEFINITIONS "rom_crc32=real_rom_crc32;rom_delay_ms=real_rom_delay_ms")

function(kw_host_tests name library)
    get_target_property(defines ${library} COMPILE_DEFINITIONS)
    set(model model_sdhci.c)
    if("KW_EMMC_HOST_DW" IN_LIST defines)
        set(model model_dw.c)
    endif()
    add_executable(host_${name} main.c bus.c mkimg.c reference.c
        model_emmc.c ${model} model_nor.c model_uart.c model_wdt.c
        test_vectors.c test_select.c test_image.c test_flow.c test_stream.c test_emmc.c test_nor.c test_wdt.c test_hook.c)
    set_target_properties(host_${name} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(host_${name} PRIVATE ${library})
    foreach(test IN LISTS ARGN)
        add_test(NAME host.${name}.${test} COMMAND host_${name} ${test})
        set_tests_properties(host.${name}.${test} PROPERTIES TIMEOUT 600)       # wall clock; main.c limits CPU time
    endforeach()
endfunction()

# The reference pair with both kinds of eMMC layout, then the other host: every test that is not about hooks.
kw_host_rom(rom_dw kwc1 kwb1 ENV)               # DW MSHC, slots in the boot areas, then NOR, stream
kw_host_rom(rom_dw_user kwc1 kwb1 ENV KW_TEST_EMMC=2)       # the same with the slots in the user area
kw_host_rom(rom_sdhci kwc1h kwb1 ENV)           # DWC_mshc
kw_host_rom(rom_sdhci_user kwc1h kwb1 ENV KW_TEST_EMMC=2)
kw_host_tests(dw rom_dw T1 T2 T3 T4 T5 T6 T7 T8 T9 T10)
kw_host_tests(dw_user rom_dw_user T4 T6 T8 T10)
kw_host_tests(sdhci rom_sdhci T2 T4 T6 T10)
kw_host_tests(sdhci_user rom_sdhci_user T4 T6)

# Derivatives: a chip with other addresses and less RAM on a board without eMMC; a silicon revision with an erratum.
kw_host_rom(rom_derived kwc1s kwb1n ENV)
kw_host_rom(rom_rev kwc1_r1 kwb1 ENV)
kw_host_tests(derived rom_derived T2 T3 T4 T5 T7 T8 T9)
kw_host_tests(rev rom_rev T6)

kw_host_rom(rom_clock kwc1t kwb1 ENV)          # the same as "dw" at another reset clock
kw_host_tests(clock rom_clock T4 T7)

# ROMs with something added or left out.
kw_host_rom(rom_plain kwc1 kwb1)                # no ENV: exactly what the chip and the board say, all hooks at default
kw_host_rom(rom_lean kwc1 kwb1 ENV KW_TEST_NOR=0 KW_TEST_STREAM=0)      # eMMC only
kw_host_rom(rom_hooks kwc1 kwb1 ENV KW_TEST_CHECK_HOOKS KW_TEST_CODE_SIZE=0x100000)     # signature check, floor, large RAM
kw_host_tests(plain rom_plain T1 T4 T6 T7)
kw_host_tests(lean rom_lean T3 T4 T6)
kw_host_tests(hooks rom_hooks T3 T9 T11)
