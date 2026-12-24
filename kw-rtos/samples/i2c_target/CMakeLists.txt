# I2C target with the examples of frames. For boards whose devicetree has an I2C controller with the alias i2c0.
set(has_i2c OFF)
foreach(dir ${KW_BOARD_DIRS})
  if(EXISTS ${dir}/board.dts)
    file(STRINGS ${dir}/board.dts found REGEX "^[ \t]*i2c0 *=")
    if(found)
      set(has_i2c ON)
    endif()
  endif()
endforeach()
if(has_i2c)
  kw_add_image(i2c_target COMPONENTS kernel work arch arch_kernel arch_common soc board boot libc crc
               SOURCES main.c examples.c
               PIN KW_CFG_I2C_TARGET=1 KW_CFG_I2C_TARGET_SLOTS=4 KW_CFG_I2C_MAP=1 KW_CFG_I2C_REC_MAX=64)
endif()
