# The C tests of the ROM (tests/subsys, tests/drivers, with harness and models) as machine code of a Cortex-M3, M4 or M7, on QEMU.
# The emulator scripts/kwemu knows only the Cortex-M0; here the C files of the ROM run for the other CPUs, as this compiler makes
# them with the flags of the ROM. As in the host tests a register access is a call of the harness: what the start code does, the
# registers themselves and the time are not tested. The programs use the C library of the toolchain (newlib, semihosting).
#
# Without qemu-system-arm the programs are still built and ctest reports the tests as skipped.
if(KW_CPU STREQUAL "cortex-m3")
    set(machine mps2-an385)
    set(ram 0x21000000)
elseif(KW_CPU STREQUAL "cortex-m4")
    set(machine mps2-an386)
    set(ram 0x21000000)
elseif(KW_CPU STREQUAL "cortex-m7")
    set(machine mps2-an500)
    set(ram 0x60000000)
else()
    return()
endif()

set(tests "${PROJECT_SOURCE_DIR}/tests")
set(eMMC sdhci)
set(cases T2 T4 T6 T10 T12)             # the lists of the host programs "sdhci" and "dw" in tests/CMakeLists.txt, without T1:
                                        # the vectors that the contract prints are for the chip id of the reference chip
if("${PROJECT_SOURCE_DIR}/drivers/mmc/dw_mshc.c" IN_LIST KW_C_SOURCES)
    set(eMMC dw)
    set(cases T2 T3 T4 T5 T6 T7 T8 T9 T10 T12 T13)
endif()

# As in the host tests: the harness wraps these two and lets their time go by.
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_crc.c" PROPERTIES COMPILE_DEFINITIONS "kw_crc32=real_kw_crc32")
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_delay.c" PROPERTIES
    COMPILE_DEFINITIONS "kw_delay_ms=real_kw_delay_ms")

set(harness main.c bus.c mkimg.c reference.c)
list(TRANSFORM harness PREPEND "${tests}/harness/")
foreach(file IN ITEMS models/model_emmc models/model_${eMMC} models/model_nor models/model_uart models/model_wdt subsys/test_vectors
        subsys/test_select subsys/test_image subsys/test_flow subsys/test_stream subsys/test_hook subsys/test_guard
        drivers/test_emmc drivers/test_nor drivers/test_wdt)
    list(APPEND harness "${tests}/${file}.c")
endforeach()
# uint32_t is "unsigned long" in this C library and "unsigned int" on the computers of the host tests. Both have 32 bits here, so
# the %u of the messages is right in fact and wrong for the compiler. Only the files of the tests, never those of the ROM.
set_source_files_properties(${harness} PROPERTIES COMPILE_OPTIONS -Wno-format)

add_executable(qemu_tests start.c ${harness} ${KW_C_SOURCES})
get_target_property(options rom COMPILE_OPTIONS)
set_target_properties(qemu_tests PROPERTIES OUTPUT_NAME qemu_tests.elf SUFFIX "" COMPILE_OPTIONS "${options}"
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld" C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(qemu_tests PRIVATE "${tests}/harness/env" "${KW_GEN}" ${KW_INCLUDES} "${tests}/harness")
target_compile_definitions(qemu_tests PRIVATE KW_HOST_TEST)
target_link_options(qemu_tests PRIVATE ${KW_CPU_FLAGS} --specs=rdimon.specs -nostartfiles -Wl,--gc-sections -Wl,--fatal-warnings
    -Wl,--defsym=qemu_ram=${ram}
    -T "${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld")

find_program(KW_QEMU qemu-system-arm)
foreach(case IN LISTS cases)
    if(KW_QEMU)
        add_test(NAME qemu.${case} COMMAND "${KW_QEMU}" -M ${machine} -display none -monitor none -serial none -semihosting-config
            enable=on,target=native,arg=qemu_tests,arg=${case} -kernel "$<TARGET_FILE:qemu_tests>")
    else()
        add_test(NAME qemu.${case} COMMAND "${CMAKE_COMMAND}" -E echo "skipped: qemu-system-arm is missing")
        set_tests_properties(qemu.${case} PROPERTIES SKIP_REGULAR_EXPRESSION "^skipped: ")
    endif()
    set_tests_properties(qemu.${case} PROPERTIES TIMEOUT 3000)      # wall clock: they take seconds, on a busy computer much more
endforeach()
