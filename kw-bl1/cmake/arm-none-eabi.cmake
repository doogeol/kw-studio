# Toolchain file: Arm GNU toolchain for bare Cortex-M. The CPU comes from the chip (KW_CPU in chip.cmake), not from here.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # nothing can be linked or run without BL1's own linker script

find_program(KW_CROSS_GCC arm-none-eabi-gcc)
find_program(KW_CROSS_OBJCOPY arm-none-eabi-objcopy)
find_program(KW_CROSS_OBJDUMP arm-none-eabi-objdump)
set(KW_CROSS_NAME arm-none-eabi-gcc)
if(KW_CROSS_GCC)
  set(CMAKE_C_COMPILER ${KW_CROSS_GCC})
  set(CMAKE_ASM_COMPILER ${KW_CROSS_GCC})
endif()
