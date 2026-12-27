# The start of a product that is updated in the field (doc/boot.md), with a shell on the serial port: for every chip that has an
# overlay here. The overlay switches off what a boot does not need.
# 직렬 포트에 셸을 두고 현장에서 업데이트하는 제품의 시작 예제다(doc/boot.md). 여기 오버레이가 있는 모든 칩용이며 오버레이는
# 부팅에 불필요한 기능을 끈다.
foreach(soc ${KW_SOC_CHAIN})
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${soc}.overlay.dts)
    kw_add_image(boot_shell COMPONENTS kernel work arch arch_kernel arch_common soc board boot crc storage shell fmt err libc
                 SOURCES main.c DT_OVERLAYS ${soc}.overlay.dts
                 CONFIG KW_CFG_STORAGE=1 KW_CFG_UPDATE=1 KW_CFG_SHELL=1 KW_CFG_UPDATE_SHELL=1
                        # `update put`: the bytes go on while a block is written; 256 are 22 ms at 115200 baud
                        # `update put`은 블록을 쓰는 동안에도 바이트가 들어온다. 115200 baud에서 256바이트는 22 ms다.
                        KW_CFG_SERIAL_RX_RING=256)
    break()
  endif()
endforeach()
