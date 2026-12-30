# The C tests of BL1 (tests/subsys, tests/drivers, with harness and models) as machine code of a Cortex-M3, M4 or M7, on QEMU.
# The emulator scripts/kwemu knows only the Cortex-M0; here the C files of BL1 run for the other CPUs, as this compiler makes them
# with the flags of BL1. As in the host tests a register access is a call of the harness: what the start code does, the registers
# themselves and the time are not tested. The program uses the C library of the toolchain (newlib, semihosting).
# BL1의 C 테스트(tests/subsys, tests/drivers, 테스트 환경과 모델 포함)를 Cortex-M3, M4 또는 M7의 기계어로 QEMU에서 실행한다.
# scripts/kwemu 에뮬레이터는 Cortex-M0만 지원한다. 여기서는 이 컴파일러가 BL1 플래그로 빌드한 BL1 C 파일을 다른 CPU에서 실행한다.
# 호스트 테스트처럼 레지스터 접근은 테스트 환경의 함수 호출로 처리한다. 시작 코드의 동작, 레지스터 자체와 시간은 테스트하지
# 않는다. 프로그램은 툴체인의 C 라이브러리(newlib, 세미호스팅)를 쓴다.
#
# Without qemu-system-arm the program is still built and ctest reports the test as skipped.
# qemu-system-arm이 없어도 프로그램은 빌드하며 ctest가 테스트를 건너뛰었다고 보고한다.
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
# tests/CMakeLists.txt의 host_dw, host_sdhci처럼 이 보드의 eMMC 호스트로 BL1 옵션을 두루 시험한다.
set(tests ${KW_BL1_DIR}/tests)
if("${KW_BL1_DIR}/drivers/mmc/dw_mshc.c" IN_LIST KW_ALL_SOURCES)
  set(emmc dw)
elseif("${KW_BL1_DIR}/drivers/mmc/dwcmshc.c" IN_LIST KW_ALL_SOURCES)
  set(emmc sdhci)
else()                                          # a board without eMMC: the program of its base has the same C files and more
                                                # eMMC가 없는 보드다. 기반 보드용 프로그램에 같은 C 파일과 추가 파일이 들어 있다.
  return()
endif()
kw_chain(Q ${KW_BOARD})
set(gen ${CMAKE_CURRENT_BINARY_DIR}/gen)
kw_dts(Q ${gen} OVERLAYS ${tests}/harness/dts/all.overlay ${tests}/harness/dts/emmc_${emmc}.overlay)
kw_sources(Q ${gen})

set(harness harness/main.c harness/bus.c harness/mkimg.c models/model_emmc.c models/model_dw.c models/model_sdhci.c
    models/model_nor.c models/model_uart.c models/model_wdt.c subsys/test_image.c subsys/test_trial.c subsys/test_powercut.c
    subsys/test_info.c subsys/test_return.c subsys/test_stream.c subsys/test_guard.c subsys/test_storage.c drivers/test_nor.c
    drivers/test_emmc.c drivers/test_device.c)
list(TRANSFORM harness PREPEND ${tests}/)
# uint32_t is "unsigned long" in this C library and "unsigned int" on the computers of the host tests. Both have 32 bits here, so
# the %u of the messages is right in fact and wrong for the compiler. Only the files of the tests, never those of BL1.
# 이 C 라이브러리에서 uint32_t는 "unsigned long"이고 호스트 테스트 컴퓨터에서는 "unsigned int"다. 여기서는 두 타입 모두
# 32비트이므로 메시지의 %u는 실제로 맞지만 컴파일러는 오류로 본다. 테스트 파일에만 적용하고 BL1 파일에는 적용하지 않는다.
set_source_files_properties(${harness} PROPERTIES COMPILE_OPTIONS -Wno-format)

add_executable(qemu_tests start.c ${harness} ${Q_ALL_SOURCES})
target_include_directories(qemu_tests PRIVATE ${tests}/harness/env)     # first: its headers include the real ones by #include_next
    # 헤더가 #include_next로 실제 헤더를 포함하므로 맨 앞에 둔다.
kw_compile_flags(qemu_tests Q ${gen})
target_include_directories(qemu_tests PRIVATE ${tests}/harness)
target_compile_definitions(qemu_tests PRIVATE KW_HOST_TEST)
set_target_properties(qemu_tests PROPERTIES SUFFIX .elf LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld)
target_link_options(qemu_tests PRIVATE ${KW_CPU_FLAGS} --specs=rdimon.specs -nostartfiles -Wl,--gc-sections -Wl,--fatal-warnings
  -Wl,--defsym=qemu_ram=${ram}
  -T ${CMAKE_CURRENT_SOURCE_DIR}/qemu.ld)

# Every test of the program but T1: the vectors that the contract prints are for the chip id of the reference chip.
# 프로그램의 테스트 중 T1만 제외한다. 규약에 실린 벡터가 참조 칩의 칩 ID용이기 때문이다.
find_program(KW_QEMU qemu-system-arm)
foreach(n RANGE 2 18)
  if(KW_QEMU)
    add_test(NAME qemu.T${n} COMMAND ${KW_QEMU} -M ${machine} -display none -monitor none -serial none
      -semihosting-config enable=on,target=native,arg=qemu_tests,arg=T${n} -kernel $<TARGET_FILE:qemu_tests>)
  else()
    add_test(NAME qemu.T${n} COMMAND ${CMAKE_COMMAND} -E echo "skipped: qemu-system-arm is missing")
    set_tests_properties(qemu.T${n} PROPERTIES SKIP_REGULAR_EXPRESSION "^skipped: ")
  endif()
  set_tests_properties(qemu.T${n} PROPERTIES TIMEOUT 3000)      # wall clock, far above what it takes: only against a hang
                                                                # 멈춤에만 대비해 실제 소요 시간보다 훨씬 길게 잡은 경과 시간이다.
endforeach()
