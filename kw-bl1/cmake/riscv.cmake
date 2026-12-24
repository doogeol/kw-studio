# Toolchain file: GNU toolchain for bare RISC-V. -march comes from the chip (KW_CPU in chip.cmake), not from here.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # nothing can be linked or run without BL1's own linker script

find_program(KW_CROSS_GCC NAMES riscv64-unknown-elf-gcc riscv32-unknown-elf-gcc riscv-none-elf-gcc)
find_program(KW_CROSS_OBJCOPY NAMES riscv64-unknown-elf-objcopy riscv32-unknown-elf-objcopy riscv-none-elf-objcopy)
find_program(KW_CROSS_OBJDUMP NAMES riscv64-unknown-elf-objdump riscv32-unknown-elf-objdump riscv-none-elf-objdump)
set(KW_CROSS_NAME riscv64-unknown-elf-gcc)
if(KW_CROSS_GCC)
  set(CMAKE_C_COMPILER ${KW_CROSS_GCC})
  set(CMAKE_ASM_COMPILER ${KW_CROSS_GCC})
endif()
