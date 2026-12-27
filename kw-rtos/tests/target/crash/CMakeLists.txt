# Real crashes and what follows: the record, the recovery, supervision and the unload of a module that failed, on the simulator.
# tests/emu/test_crash.py drives it through its shell and reads the records with "kw crash".
# 시뮬레이터에서 실제 크래시와 이후 기록, 복구, 감시, 실패한 모듈의 언로드를 시험한다. tests/emu/test_crash.py가 셸로 제어하고 "kw
# crash"로 기록을 읽는다.
kw_add_image(crash
  COMPONENTS kernel work fs littlefs module arch arch_kernel arch_common soc boot libc libgcc crc fmt err mline shell diag
  SOURCES    main.c
  CONFIG     KW_CFG_SHELL=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_IMAGE_INFO=1 KW_CFG_CRASH_RECORD=1 KW_CFG_SUPERVISE=1
             KW_CFG_RECOVERY=1 KW_CFG_DIAG_SHELL=1 KW_CFG_SYS_WORKQ_STACK_SIZE=2304
  DT_OVERLAYS ${KW_ROOT}/soc/emu_m0/console.overlay.dts
  EXPORTS    ALL)
kw_add_module(crashing FIRMWARE crash SOURCES crashing.c KIND app STACK 2048 PRIO 5)
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS crashing)
add_test(NAME emu.crash
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_crash.py $<TARGET_FILE:crash.elf>
          ${CMAKE_BINARY_DIR}/images/crash/gen/devicetree_generated.json ${CMAKE_CURRENT_BINARY_DIR}/crashing.kwm)
set_tests_properties(emu.crash PROPERTIES LABELS emu TIMEOUT 1200)
