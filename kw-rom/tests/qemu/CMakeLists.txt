# The C tests of the ROM (tests/subsys, tests/drivers, with harness and models) as machine code of a Cortex-M3, M4 or M7, on QEMU.
# The emulator scripts/kwemu knows only the Cortex-M0; here the C files of the ROM run for the other CPUs, as this compiler makes
# them with the flags of the ROM. As in the host tests a register access is a call of the harness: what the start code does, the
# registers themselves and the time are not tested. The programs use the C library of the toolchain (newlib, semihosting).
# ROM의 C 테스트(tests/subsys, tests/drivers와 하네스, 모델)를 Cortex-M3, M4 또는 M7 기계어로 QEMU에서 실행한다. scripts/kwemu
# 에뮬레이터는 Cortex-M0만 지원한다. 여기서는 이 컴파일러가 ROM 플래그로 만든 다른 CPU용 ROM C 코드를 실행한다. 호스트 테스트처럼
# 레지스터 접근은 하네스 호출이므로 시작 코드의 동작, 레지스터 자체와 시간은 검사하지 않는다. 프로그램은 툴체인의 C
# 라이브러리(newlib, 세미호스팅)를 쓴다.
#
# Without qemu-system-arm the programs are still built and ctest reports the tests as skipped.
# qemu-system-arm이 없어도 프로그램은 빌드하고 ctest는 테스트를 건너뛰었다고 보고한다.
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
                                        # tests/CMakeLists.txt의 호스트 프로그램 "sdhci"와 "dw" 목록에서 T1을 뺀다. 계약에 나온
                                        # 벡터는 기준 칩의 칩 ID용이다.
if("${PROJECT_SOURCE_DIR}/drivers/mmc/dw_mshc.c" IN_LIST KW_C_SOURCES)
    set(eMMC dw)
    set(cases T2 T3 T4 T5 T6 T7 T8 T9 T10 T12 T13)
elseif(NOT "${PROJECT_SOURCE_DIR}/drivers/mmc/dwcmshc.c" IN_LIST KW_C_SOURCES)
    # The host-model suite assumes an eMMC host. A NOR-only board has neither model.
    message(STATUS "kw-rom: eMMC model tests do not apply to this board")
    return()
endif()

# As in the host tests: the harness wraps these two and lets their time go by.
# 호스트 테스트와 마찬가지로 하네스가 두 함수를 감싸서 시간이 흐르게 한다.
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_crc.c" PROPERTIES COMPILE_DEFINITIONS "kw_crc32=real_kw_crc32")
set_source_files_properties("${PROJECT_SOURCE_DIR}/lib/utils/kw_delay.c" PROPERTIES
    COMPILE_DEFINITIONS "kw_delay_ms=real_kw_delay_ms")

set(harness main.c bus.c mkimg.c reference.c)
list(TRANSFORM harness PREPEND "${tests}/harness/")
foreach(file IN ITEMS models/model_emmc models/model_${eMMC} models/model_nor models/model_uart models/model_wdt subsys/test_vectors
        subsys/test_select subsys/test_image subsys/test_flow subsys/test_stream subsys/test_hook subsys/test_guard
        drivers/test_emmc drivers/test_nor drivers/test_wdt drivers/test_device)
    list(APPEND harness "${tests}/${file}.c")
endforeach()
# uint32_t is "unsigned long" in this C library and "unsigned int" on the computers of the host tests. Both have 32 bits here, so
# the %u of the messages is right in fact and wrong for the compiler. Only the files of the tests, never those of the ROM.
# 이 C 라이브러리의 uint32_t는 "unsigned long"이고 호스트 테스트 컴퓨터에서는 "unsigned int"다. 여기서는 둘 다 32비트라 메시지의
# %u가 실제로는 맞지만 컴파일러는 틀렸다고 본다. 테스트 파일에만 적용하며 ROM 파일에는 적용하지 않는다.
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
list(APPEND cases T14 T15)
foreach(case IN LISTS cases)
    if(KW_QEMU)
        add_test(NAME qemu.${case} COMMAND "${KW_QEMU}" -M ${machine} -display none -monitor none -serial none -semihosting-config
            enable=on,target=native,arg=qemu_tests,arg=${case} -kernel "$<TARGET_FILE:qemu_tests>")
    else()
        add_test(NAME qemu.${case} COMMAND "${CMAKE_COMMAND}" -E echo "skipped: qemu-system-arm is missing")
        set_tests_properties(qemu.${case} PROPERTIES SKIP_REGULAR_EXPRESSION "^skipped: ")
    endif()
    set_tests_properties(qemu.${case} PROPERTIES TIMEOUT 3000)      # wall clock: they take seconds, on a busy computer much more
        # 실제 경과 시간이다. 보통 몇 초지만 컴퓨터가 바쁘면 훨씬 오래 걸린다.
endforeach()
