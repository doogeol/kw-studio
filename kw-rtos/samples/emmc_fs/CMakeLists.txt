# For every board with KW_CFG_EMMC=1, derived ones included: the last file of the chain that names the option counts.
# 파생 보드를 포함해 KW_CFG_EMMC=1인 모든 보드에 적용한다. 체인에서 이 옵션을 지정한 마지막 파일이 결정한다.
set(emmc 0)
foreach(board ${KW_BOARD_CHAIN})
  foreach(option ${KW_BOARD_CONFIG_${board}})
    if(option MATCHES "^KW_CFG_EMMC=([01])$")
      set(emmc ${CMAKE_MATCH_1})
    endif()
  endforeach()
endforeach()
# Off: a medium that cannot be mounted is left as it is. On, for a blank medium: it is formatted, which erases the partition.
# 끄면 마운트할 수 없는 매체를 그대로 둔다. 빈 매체에 쓰려고 켜면 포맷하므로 파티션 내용이 지워진다.
option(KW_SAMPLE_EMMC_FS_FORMAT "samples/emmc_fs: FORMAT (erase) the partition fs if it cannot be mounted" OFF)
if(emmc)
  set_source_files_properties(main.c PROPERTIES COMPILE_DEFINITIONS KW_SAMPLE_EMMC_FS_FORMAT=$<BOOL:${KW_SAMPLE_EMMC_FS_FORMAT}>)
  kw_add_image(emmc_fs COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc storage fs littlefs
               SOURCES main.c CONFIG KW_CFG_FS=1 KW_CFG_STORAGE=1)
endif()
