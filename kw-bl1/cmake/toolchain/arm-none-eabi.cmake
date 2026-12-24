# Toolchain file: Arm GNU toolchain for bare Cortex-M. The board names its chip, and the chip its CPU (KW_CPU in soc.cmake).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # nothing can be linked or run without BL1's own linker script
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_BOARD)

include("${CMAKE_CURRENT_LIST_DIR}/../kw_chain.cmake")
kw_chain(KW "${KW_BOARD}")                          # KW_ARCH, KW_CPU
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
