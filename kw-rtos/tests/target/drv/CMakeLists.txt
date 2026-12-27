# The drivers of clock, UART, SPI, flash, timer, watchdog and DMA as machine code on scripts/kwemu, on the real kernel with one
# core and with two, and the sample whose two threads share a flash chip and a console. The stub that starts them is that of
# ../kernel; the runner attaches the C models of devices.dtsi.
# scripts/kwemu에서 실제 커널에 클록, UART, SPI, 플래시, 타이머, 워치독, DMA 드라이버를 넣고 단일 코어와 두 코어로 기계어를
# 실행한다. 두 스레드가 플래시 칩과 콘솔을 공유하는 예제도 실행한다. 시동 스텁은 ../kernel의 것을 쓰고 실행기는 devices.dtsi의 C
# 모델을 연결한다.
if(NOT KW_BOARD MATCHES "^emu_m[03]$")      # the boards of the other tests with drivers
                                            # 드라이버를 쓰는 다른 테스트의 보드
  return()
endif()
set(runner ${KW_ROOT}/tests/emu/kernel/run_drv.py)
foreach(cores 1 2)
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=2)
  endif()
  set(rest PIN ${pin}
      CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_STORAGE=1 KW_CFG_SERIAL_RX_RING=64)
  set(common DT_OVERLAYS drv.overlay.dts ${rest})
  set(components kernel work arch arch_kernel arch_common soc boot libc crc storage)
  kw_add_image(drv_${cores} COMPONENTS ${components} SOURCES app.c ${common})
  kw_add_image(two_users_${cores} COMPONENTS ${components} fmt print err SOURCES ${KW_ROOT}/samples/two_users/main.c ${common})
  set(images drv_${cores} two_users_${cores})
  if(cores EQUAL 2)                                     # and with the data of both flash chips by DMA, which takes more of both stacks
                                                        # 두 플래시 칩 모두 DMA로 데이터를 전송하는 구성도 쓴다. 두 스택을 모두 더
                                                        # 많이 사용한다
    kw_add_image(drv_dma COMPONENTS ${components} SOURCES app.c DT_OVERLAYS drv.overlay.dts drv_dma.overlay.dts ${rest})
    list(APPEND images drv_dma)
    # Measured 2026-12-27, two-core Cortex-M0, GCC 10.3, 11.3, 12.3, 13.3, 14.3, 15.3: 552, 604, 548, 580, 572, 564 bytes;
    # Cortex-M3: 520 to 536. The limit was 592, set from 13.3 alone: the 604 of 11.3 is how that compiler lays out the frames.
    # 2026-12-27에 코어 2개인 Cortex-M0에서 측정했다. GCC 10.3, 11.3, 12.3, 13.3, 14.3, 15.3 순서로 552, 604, 548, 580, 572,
    # 564바이트다. Cortex-M3에서는 520~536바이트였다. 기존 한도 592는 13.3만 기준으로 정했다. 11.3의 604는 해당 컴파일러의 프레임
    # 배치 방식에서 나온다.
    set(limits_drv_dma --stack 608 --handler 200)
  endif()
  foreach(image ${images})
    add_test(NAME emu.${image}
      COMMAND ${KW_PYTHON} -B ${runner} ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf $<TARGET_FILE:${image}.elf>
              --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER} ${limits_${image}})
    set_tests_properties(emu.${image} PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
  endforeach()
endforeach()
# Negative control: the flash chips are gone when the first thread comes to them, and the program says so.
# 음성 대조군에서는 첫 스레드가 접근할 때 플래시 칩이 사라져 있고 프로그램이 이를 알린다.
add_test(NAME emu.drv_removed
  COMMAND ${KW_PYTHON} -B ${runner} ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf $<TARGET_FILE:drv_1.elf>
          --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER} --fault removed)
set_tests_properties(emu.drv_removed PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77
                     PASS_REGULAR_EXPRESSION "FAILED drv_1.elf: kwemu: exit code 0x[12][0-9a-f][0-9a-f] ")
add_test(NAME emu.drv_planted
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/planted_drv.py ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf
          ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(emu.drv_planted PROPERTIES LABELS emu TIMEOUT 1200 SKIP_RETURN_CODE 77)
