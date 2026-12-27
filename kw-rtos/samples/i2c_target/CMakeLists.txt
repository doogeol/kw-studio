# I2C target with the examples of frames. For boards whose devicetree has an I2C controller with the alias i2c0.
# 프레임 예제를 포함한 I2C 타깃이다. devicetree에 i2c0 별칭의 I2C 컨트롤러가 있는 보드용이다.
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
