# The C tests of BL1 (tests/subsys, tests/drivers, with harness and models) as machine code of a Cortex-M3, M4 or M7, on QEMU.
# The emulator scripts/kwemu knows only the Cortex-M0; here the C files of BL1 run for the other CPUs, as this compiler makes them
# with the flags of BL1. As in the host tests a register access is a call of the harness: what the start code does, the registers
# themselves and the time are not tested. The program uses the C library of the toolchain (newlib, semihosting).
#
# Without qemu-system-arm the program is still built and ctest reports the test as skipped.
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

# The program sweeps the options of BL1 like host_dw and host_sdhci of tests/CMakeLists.txt, with the eMMC host of this board.
set(tests ${KW_BL1_DIR}/tests)
if("${KW_BL1_DIR}/drivers/mmc/dw_mshc.c" IN_LIST KW_ALL_SOURCES)
  set(emmc dw)
elseif("${KW_BL1_DIR}/drivers/mmc/dwcmshc.c" IN_LIST KW_ALL_SOURCES)
  set(emmc sdhci)
else()                                          # a board without eMMC: the program of its base has the same C files and more
  return()
endif()
kw_chain(Q ${KW_BOARD})
set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen)
kw_dts(Q ${gen} OVERLAYS ${tests}/harness/dts/all.overlay ${tests}/harness/dts/emmc_${emmc}.overlay)
kw_sources(Q ${gen})

set(harness harness/main.c harness/bus.c harness/mkimg.c models/model_emmc.c models/model_dw.c models/model_sdhci.c
    models/model_nor.c models/model_uart.c models/model_wdt.c subsys/test_image.c subsys/test_trial.c subsys/test_powercut.c
    subsys/test_info.c subsys/test_return.c subsys/test_stream.c subsys/test_guard.c drivers/test_nor.c drivers/test_emmc.c)
list(TRANSFORM harness PREPEND ${tests}/)
# uint32_t is "unsigned long" in this C library and "unsigned int" on the computers of the host tests. Both have 32 bits here, so
# the %u of the messages is right in fact and wrong for the compiler. Only the files of the tests, never those of BL1.
set_source_files_properties(${harness} PROPERTIES COMPILE_OPTIONS -Wno-format)

add_executable(qemu_tests start.c ${harness} ${Q_ALL_SOURCES})
target_include_directories(qemu_tests PRIVATE ${tests}/harness/env)     # first: its headers include the real ones by #include_next
kw_compile_flags(qemu_tests Q ${gen})
target_include_directories(qemu_tests PRIVATE ${tests}/harness)
target_compile_definitions(qemu_tests PRIVATE KW_HOST_TEST)
set_target_properties(qemu_tests PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld)
target_link_options(qemu_tests PRIVATE ${KW_CPU_FLAGS} --specs=rdimon.specs -nostartfiles -Wl,--gc-sections -Wl,--fatal-warnings
  -Wl,--defsym=qemu_ram=${ram}
  -T ${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld)

# Every test of the program but T1: the vectors that the contract prints are for the chip id of the reference chip.
find_program(KW_QEMU qemu-system-arm)
foreach(n RANGE 2 16)
  if(KW_QEMU)
    add_test(NAME qemu.T${n} COMMAND ${KW_QEMU} -M ${machine} -display none -monitor none -serial none
      -semihosting-config enable=on,target=native,arg=qemu_tests,arg=T${n} -kernel $<TARGET_FILE:qemu_tests>)
  else()
    add_test(NAME qemu.T${n} COMMAND ${CMAKE_COMMAND} -E echo "skipped: qemu-system-arm is missing")
    set_tests_properties(qemu.T${n} PROPERTIES SKIP_REGULAR_EXPRESSION "^skipped: ")
  endif()
  set_tests_properties(qemu.T${n} PROPERTIES TIMEOUT 3000)      # wall clock, far above what it takes: only against a hang
endforeach()
