# The target role of class i2c as machine code on scripts/kwemu: the examples of samples/i2c_target and the driver xi2c, with the C
# model of its controller. The stub that starts it is that of ../kernel. The test compares results, and on a CPU whose numbers it knows also the cycles of the handler.
# scripts/kwemu에서 i2c 클래스의 타깃 역할을 기계어로 실행한다. samples/i2c_target의 예제와 xi2c 드라이버, 컨트롤러의 C 모델을
# 쓴다. 시동 스텁은 ../kernel의 것이다. 결과를 비교하고 기준 수치가 있는 CPU에서는 핸들러의 사이클 수도 비교한다.
set(core_counts 1)
if(KW_BOARD MATCHES "^emu_m[03]$")          # the boards whose chip has a second core for the tests of tests/target/kernel, too
                                            # tests/target/kernel 테스트에서도 칩의 두 번째 코어를 쓰는 보드들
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
