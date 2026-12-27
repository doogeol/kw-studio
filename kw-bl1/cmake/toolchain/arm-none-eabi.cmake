# Toolchain file: Arm GNU toolchain for bare Cortex-M. The board names its chip, and the chip its CPU (KW_CPU in soc.cmake).
# 운영체제 없는 Cortex-M용 Arm GNU 툴체인 파일이다. 보드가 칩을 지정하고 칩이 CPU를 지정한다(soc.cmake의 KW_CPU).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # nothing can be linked or run without BL1's own linker script
                                                    # BL1 자체 링커 스크립트 없이는 링크하거나 실행할 수 없다.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_BOARD)

include("${CMAKE_CURRENT_LIST_DIR}/../kw_chain.cmake")
kw_chain(KW "${KW_BOARD}")                          # KW_ARCH, KW_CPU
                                                    # KW_ARCH와 KW_CPU
if(NOT KW_ARCH STREQUAL "arm")
  message(FATAL_ERROR "board \"${KW_BOARD}\" has a CPU of the architecture ${KW_ARCH}: use cmake/toolchain/${KW_ARCH}.cmake")
endif()

find_program(KW_CROSS_GCC arm-none-eabi-gcc)
find_program(KW_CROSS_OBJCOPY arm-none-eabi-objcopy)
find_program(KW_CROSS_OBJDUMP arm-none-eabi-objdump)
set(KW_CROSS_NAME arm-none-eabi-gcc)
if(KW_CROSS_GCC)
  set(CMAKE_C_COMPILER ${KW_CROSS_GCC})
  set(CMAKE_ASM_COMPILER ${KW_CROSS_GCC})
endif()
