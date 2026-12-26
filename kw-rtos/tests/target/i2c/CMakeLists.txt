# The target role of class i2c as machine code on scripts/kwemu: the examples of samples/i2c_target and the driver xi2c, with the C
# model of its controller. The stub that starts it is that of ../kernel. The test compares results, and on a CPU whose numbers it knows also the cycles of the handler.
set(core_counts 1)
if(KW_BOARD MATCHES "^emu_m[03]$")          # the boards whose chip has a second core for the tests of tests/target/kernel, too
  list(APPEND core_counts 2)
endif()
foreach(cores ${core_counts})
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=2)
  endif()
  kw_add_image(i2ct_${cores} COMPONENTS kernel work arch arch_kernel arch_common soc boot libc crc
               SOURCES app.c ${KW_ROOT}/samples/i2c_target/examples.c
               DT_OVERLAYS i2c.overlay.dts
               CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
               PIN KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 KW_CFG_I2C_REC_MAX=64 ${pin})
  add_test(NAME emu.i2ct_${cores}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_i2c.py ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf
            $<TARGET_FILE:i2ct_${cores}.elf> --out ${CMAKE_CURRENT_BINARY_DIR}/models --cc ${CMAKE_C_COMPILER})
  set_tests_properties(emu.i2ct_${cores} PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()
