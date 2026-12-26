# The start of a product that is updated in the field (doc/boot.md), with a shell on the serial port: for every chip that has an
# overlay here. The overlay switches off what a boot does not need.
foreach(soc ${KW_SOC_CHAIN})
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${soc}.overlay.dts)
    kw_add_image(boot_shell COMPONENTS kernel work arch arch_kernel arch_common soc board boot crc storage shell fmt err libc
                 SOURCES main.c DT_OVERLAYS ${soc}.overlay.dts
                 CONFIG KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1
                        # `update put`: the bytes go on while a block is written; 256 are 22 ms at 115200 baud
                        KW_CFG_SERIAL_RX_RING=256)
    break()
  endif()
endforeach()
