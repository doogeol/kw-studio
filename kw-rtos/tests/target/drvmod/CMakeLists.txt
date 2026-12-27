# A device driver as a module file, with its device, two threads that use it, sleep and removal; and a program of plain C. As
# machine code on scripts/kwemu, with the C model of the SPMI controller. The stub that starts it is that of ../kernel.
# 모듈 파일 형태의 장치 드라이버와 장치, 이를 쓰는 두 스레드, 절전과 제거, 일반 C 프로그램을 시험한다. scripts/kwemu에서 SPMI
# 컨트롤러의 C 모델과 함께 기계어로 실행한다. 시동 스텁은 ../kernel의 것을 쓴다.
set(stub ${CMAKE_BINARY_DIR}/tests/target/kernel/stub.elf)
set(core_counts 1)
if(KW_BOARD MATCHES "^emu_m[03]$")          # the boards whose chip has a second core for the tests of ../kernel, too
                                            # ../kernel 테스트에서도 칩의 두 번째 코어를 쓰는 보드들
  list(APPEND core_counts 2)
endif()
# A component, because the export step has to find the header.
# 내보내기 단계에서 헤더를 찾아야 하므로 구성 요소로 만든다.
kw_component(drvmod_app SOURCES main.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
foreach(cores ${core_counts})
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=2)
  endif()
  kw_add_image(drvmod_${cores} COMPONENTS kernel work arch arch_kernel arch_common soc boot libc libgcc crc module drvmod_app
               DT_OVERLAYS drvmod.overlay.dts DT_MODULES xspmi
               CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
                      KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1
               PIN ${pin} EXPORTS ALL)
endforeach()
# The module files are built once, for the firmware with one core, and loaded by both.
# 모듈 파일은 단일 코어 펌웨어용으로 한 번 빌드하고 두 펌웨어가 모두 로드한다.
kw_add_module(drvmod_xspmi FIRMWARE drvmod_1 SOURCES ${KW_ROOT}/drivers/spmi/xspmi.c xspmi_drv.c INCLUDES ${KW_ROOT}/drivers)
kw_add_module(drvmod_pair  FIRMWARE drvmod_1 SOURCES pair.c)
kw_add_module(plain        FIRMWARE drvmod_1 SOURCES plain.c KIND app STACK 512 PRIO 8)
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS drvmod_xspmi drvmod_pair plain)
foreach(cores ${core_counts})
  add_test(NAME emu.drvmod_${cores}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_drvmod.py ${stub} $<TARGET_FILE:drvmod_${cores}.elf>
            ${CMAKE_CURRENT_BINARY_DIR} --out ${CMAKE_CURRENT_BINARY_DIR}/models-${cores})
  set_tests_properties(emu.drvmod_${cores} PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()
