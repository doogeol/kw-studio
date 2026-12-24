# For every board with KW_CFG_EMMC=1, derived ones included: the last file of the chain that names the option counts.
set(emmc 0)
foreach(board ${KW_BOARD_CHAIN})
  foreach(option ${KW_BOARD_CONFIG_${board}})
    if(option MATCHES "^KW_CFG_EMMC=([01])$")
      set(emmc ${CMAKE_MATCH_1})
    endif()
  endforeach()
endforeach()
if(emmc)
  kw_add_image(emmc_fs COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc storage fs littlefs
               SOURCES main.c CONFIG KW_CFG_FS=1 KW_CFG_STORAGE=1)
endif()
