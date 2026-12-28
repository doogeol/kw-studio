# A shell on the console of the simulator, with every option of component diag: the firmware at the other end of the tools that
# talk to a device (scripts/kwcli/link.py, scripts/kwemu/__main__.py).
# diag 구성 요소의 모든 옵션을 켠 시뮬레이터 콘솔 셸이다. 장치와 통신하는 도구(scripts/kwcli/link.py, scripts/kwemu/__main__.py)의
# 상대편 펌웨어다.
kw_add_image(diag_shell
  COMPONENTS kernel work arch arch_kernel arch_common soc boot libc libgcc crc fmt err mline shell diag
  SOURCES    main.c
  CONFIG     KW_CFG_SHELL=1 KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=4 KW_CFG_COUNTERS=1 KW_CFG_CRASH_RECORD=1 KW_CFG_SUPERVISE=1
             KW_CFG_RECOVERY=1 KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1 KW_CFG_MEM_STATS=1
  DT_OVERLAYS ${KW_ROOT}/soc/emu_m0/console.overlay.dts)
add_test(NAME emu.runner
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_runner.py $<TARGET_FILE:diag_shell.elf>
          ${CMAKE_BINARY_DIR}/images/diag_shell/gen/devicetree_generated.json)
set_tests_properties(emu.runner PROPERTIES LABELS emu TIMEOUT 600)
add_test(NAME emu.status
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_status.py $<TARGET_FILE:diag_shell.elf>
          ${CMAKE_BINARY_DIR}/images/diag_shell/gen/devicetree_generated.json)
set_tests_properties(emu.status PROPERTIES LABELS emu TIMEOUT 600)
# The log of a real firmware: its texts are in the ELF file only, and it survives a warm reset. The ring
# holds the records of two starts, and every core writes some.
# 실제 펌웨어 로그다. 텍스트는 ELF 파일에만 있고 로그는 웜 리셋 후에도 남는다. 링에 두 번의 시동 기록이 들어간다.
# 코어마다 기록을 남기므로 코어가 많으면 링도 커야 한다.
set(ring 1024)
kw_get_config(diag_shell KW_CFG_NUM_CORES cores)
if(cores GREATER 4)
  set(ring 4096)
endif()
kw_add_image(diag_log
  COMPONENTS kernel work arch arch_kernel arch_common soc boot libc libgcc crc fmt err mline shell diag
  SOURCES    log_main.c
  CONFIG     KW_CFG_SHELL=1 KW_CFG_IMAGE_INFO=1 KW_CFG_LOG_LEVEL=4 KW_CFG_LOG_KEEP=1 KW_CFG_LOG_RING=${ring} KW_CFG_COUNTERS=1
             KW_CFG_DIAG_SHELL=1
  DT_OVERLAYS ${KW_ROOT}/soc/emu_m0/console.overlay.dts)
add_test(NAME emu.log
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_log.py $<TARGET_FILE:diag_log.elf>
          ${CMAKE_BINARY_DIR}/images/diag_log/gen/devicetree_generated.json)
set_tests_properties(emu.log PROPERTIES LABELS emu TIMEOUT 600)
add_test(NAME emu.send
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_send.py $<TARGET_FILE:diag_shell.elf>
          ${CMAKE_BINARY_DIR}/images/diag_shell/gen/devicetree_generated.json)
set_tests_properties(emu.send PROPERTIES LABELS emu TIMEOUT 1200)
