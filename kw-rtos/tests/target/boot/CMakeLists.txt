# A firmware that is updated in the field, as machine code on scripts/kwemu: the shell commands boot and update, the updater, the
# partition layer, class flash and the driver xspi, with the C models of the SPI controller and the NOR chip. The runner is the
# rest of the world: reset, watchdog, the stage before the firmware and the sender of the image (tests/emu/boot/).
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
foreach(fault ignores_request forgets_request)
  add_test(NAME emu.boot_control_${fault}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/boot/run_update.py $<TARGET_FILE:upd_app.elf> update --fault ${fault}
            --out ${CMAKE_CURRENT_BINARY_DIR}/models)
  set_tests_properties(emu.boot_control_${fault} PROPERTIES LABELS emu TIMEOUT 900 SKIP_RETURN_CODE 77)
endforeach()

# The same for the virtual chip of the boot contract: build/<...>/images/upd_virtual_chip/upd_virtual_chip.img is what the chain
# test of the boot projects takes as its firmware. It is only built here.
if(KW_BOARD STREQUAL "emu_m0")
  kw_add_image(upd_virtual_chip COMPONENTS kernel work arch arch_kernel arch_common soc boot crc storage shell fmt err libc
               SOURCES virtual_chip.c
               DT_OVERLAYS virtual_chip.overlay.dts
               CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=8000000 KW_CFG_HANDLER_STACK_SIZE=1024
               PIN KW_CFG_NUM_CORES=2 KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1 KW_CFG_EMMC=1)
  get_property(targets GLOBAL PROPERTY KW_SET_upd_virtual_chip_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE KW_SOC_EMU_NO_IPI)
  endforeach()
endif()
