# Two threads that share a flash chip and a console. For boards with a partition "nor-data", derived ones included.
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
