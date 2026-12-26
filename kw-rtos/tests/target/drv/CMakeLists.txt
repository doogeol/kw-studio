# The drivers of clock, UART, SPI, flash, timer, watchdog and DMA as machine code on scripts/kwemu, on the real kernel with one
# core and with two, and the sample whose two threads share a flash chip and a console. The stub that starts them is that of
# ../kernel; the runner attaches the C models of devices.dtsi.
if(NOT KW_BOARD MATCHES "^emu_m[03]$")      # the boards of the other tests with drivers
  return()
endif()
set(runner ${KW_ROOT}/tests/emu/kernel/run_drv.py)
foreach(cores 1 2)
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=2)
  endif()
  set(common DT_OVERLAYS drv.overlay.dts PIN ${pin}
      CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_STORAGE=1 KW_CFG_SERIAL_RX_RING=64)
  set(components kernel work arch arch_kernel arch_common soc boot libc crc storage)
  kw_add_image(drv_${cores} COMPONENTS ${components} SOURCES app.c ${common})
  kw_add_image(two_users_${cores} COMPONENTS ${components} fmt print err SOURCES ${KW_ROOT}/samples/two_users/main.c ${common})
  foreach(image drv two_users)
    add_test(NAME emu.${image}_${cores}
      COMMAND ${KW_PYTHON} -B ${runner} ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf $<TARGET_FILE:${image}_${cores}.elf>
              --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER})
    set_tests_properties(emu.${image}_${cores} PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
  endforeach()
endforeach()
# Negative control: the flash chips are gone when the first thread comes to them, and the program says so.
add_test(NAME emu.drv_removed
  COMMAND ${KW_PYTHON} -B ${runner} ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf $<TARGET_FILE:drv_1.elf>
          --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER} --fault removed)
set_tests_properties(emu.drv_removed PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77
                     PASS_REGULAR_EXPRESSION "FAILED drv_1.elf: kwemu: exit code 0x1")
add_test(NAME emu.drv_planted
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/planted_drv.py ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf
          ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(emu.drv_planted PROPERTIES LABELS emu TIMEOUT 1200 SKIP_RETURN_CODE 77)
