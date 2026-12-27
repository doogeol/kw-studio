# Example modules of the firmware modhost: two drivers, a program, a driver in two files.
# 펌웨어 modhost의 예제 모듈로 드라이버 두 개, 프로그램 하나, 파일 두 개로 된 드라이버 하나가 있다.
kw_add_module(hello_drv    FIRMWARE modhost SOURCES hello_drv.c)
kw_add_module(shellcmd_drv FIRMWARE modhost SOURCES shellcmd_drv.c)
kw_add_module(counter_app  FIRMWARE modhost SOURCES counter_app.c)
kw_add_module(twofile_drv  FIRMWARE modhost SOURCES twofile_a.c twofile_b.c)
if(NOT TARGET hello_drv)                               # this board leaves modhost out
                                                       # 이 보드는 modhost를 제외한다.
  return()
endif()
set(modules hello_drv shellcmd_drv counter_app twofile_drv)

# The modules in the firmware that they are made for: on the simulator of this tree (boards of the emu_m0 family), and in the
# emulator of the Python package unicorn, function by function (Cortex-M3).
# 대상 펌웨어 안에서 모듈을 실행한다. 이 트리의 시뮬레이터(emu_m0 계열 보드)와 Python 패키지 unicorn의 에뮬레이터(Cortex-M3)에서
# 함수별로 실행한다.
if("emu_m0" IN_LIST KW_SOC_CHAIN)
  add_custom_target(test-modules
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_modules_m0.py --modhost $<TARGET_FILE:modhost.elf>
            --modules ${CMAKE_CURRENT_BINARY_DIR}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules modhost ${modules})
endif()
if(KW_CPU STREQUAL "cortex-m3")
  add_custom_target(test-modules-unicorn
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/emu_modules.py $<TARGET_FILE:modhost.elf> ${CMAKE_CURRENT_BINARY_DIR}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules-unicorn modhost ${modules})
endif()
