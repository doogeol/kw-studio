# A firmware that is updated in the field, as machine code on scripts/kwemu: the shell commands boot and update, the updater, the
# partition layer, class flash and the driver xspi, with the C models of the SPI controller and the NOR chip. The runner is the
# rest of the world: reset, watchdog, the stage before the firmware and the sender of the image (tests/emu/boot/).
# 현장에서 업데이트하는 펌웨어를 scripts/kwemu에서 기계어로 실행한다. 셸 명령 boot와 update, 업데이터, 파티션 계층, flash 클래스,
# xspi 드라이버와 SPI 컨트롤러 및 NOR 칩의 C 모델을 사용한다. 실행기가 리셋, 워치독, 펌웨어 이전 단계와 이미지 송신기 역할을
# 한다(tests/emu/boot/).
if(NOT KW_BOARD MATCHES "^emu_m[03]$")
  return()
endif()
kw_add_image(upd_app COMPONENTS kernel work arch arch_kernel arch_common soc boot crc storage shell fmt err libc
             SOURCES app.c
             DT_OVERLAYS nor.overlay.dts
             CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
             PIN KW_CFG_NUM_CORES=2 KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1)
foreach(way update no_block)
  add_test(NAME emu.boot_${way}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/boot/run_update.py $<TARGET_FILE:upd_app.elf> ${way}
            --out ${CMAKE_CURRENT_BINARY_DIR}/models)
  set_tests_properties(emu.boot_${way} PROPERTIES LABELS emu TIMEOUT 900 SKIP_RETURN_CODE 77)
endforeach()
# The same firmware with what the tools of the PC talk to: "kw update" installs an image, tries it and confirms it.
# 같은 펌웨어에 PC 도구가 통신할 기능을 넣는다. "kw update"가 이미지를 설치하고 시험한 뒤 확정한다.
kw_add_image(upd_diag COMPONENTS kernel work arch arch_kernel arch_common soc boot crc storage shell fmt err libc mline diag
             SOURCES app.c
             DT_OVERLAYS nor.overlay.dts
             CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
             PIN KW_CFG_NUM_CORES=2 KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1 KW_CFG_IMAGE_INFO=1
                 KW_CFG_DIAG_SHELL=1 KW_CFG_XFER=1)
add_test(NAME emu.boot_kw_update
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/boot/run_update.py $<TARGET_FILE:upd_diag.elf> kw_update
          --out ${CMAKE_CURRENT_BINARY_DIR}/models)
set_tests_properties(emu.boot_kw_update PROPERTIES LABELS emu TIMEOUT 1200 SKIP_RETURN_CODE 77)
# Negative controls: a stage before the firmware that breaks the boot contract has to be noticed.
# 음성 대조군으로 펌웨어 이전 단계가 부트 규약을 위반하면 반드시 감지해야 한다.
foreach(fault ignores_request forgets_request)
  add_test(NAME emu.boot_control_${fault}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/boot/run_update.py $<TARGET_FILE:upd_app.elf> update --fault ${fault}
            --out ${CMAKE_CURRENT_BINARY_DIR}/models)
  set_tests_properties(emu.boot_control_${fault} PROPERTIES LABELS emu TIMEOUT 900 SKIP_RETURN_CODE 77)
endforeach()
