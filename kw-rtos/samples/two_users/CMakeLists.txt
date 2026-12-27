# Two threads that share a flash chip and a console. For boards with a partition "nor-data", derived ones included.
# 플래시 칩과 콘솔을 공유하는 스레드 두 개다. 파생 보드를 포함해 "nor-data" 파티션이 있는 보드용이다.
set(has_partition OFF)
foreach(dir ${KW_BOARD_DIRS})
  if(EXISTS ${dir}/board.dts)
    file(STRINGS ${dir}/board.dts found REGEX "^[ \t]*label = \"nor-data\"")
    if(found)
      set(has_partition ON)
    endif()
  endif()
endforeach()
if(has_partition)
  kw_add_image(two_users COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc storage fmt print err
               SOURCES main.c CONFIG KW_CFG_STORAGE=1)
endif()
