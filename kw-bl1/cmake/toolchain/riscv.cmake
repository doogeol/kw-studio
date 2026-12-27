# Toolchain file: GNU toolchain for bare RISC-V. The board names its chip, and the chip its -march (KW_CPU in soc.cmake).
# 운영체제 없는 RISC-V용 GNU 툴체인 파일이다. 보드가 칩을 지정하고 칩이 -march를 지정한다(soc.cmake의 KW_CPU).
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)   # nothing can be linked or run without BL1's own linker script
                                                    # BL1 자체 링커 스크립트 없이는 링크하거나 실행할 수 없다.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_BOARD)

include("${CMAKE_CURRENT_LIST_DIR}/../kw_chain.cmake")
kw_chain(KW "${KW_BOARD}")                          # KW_ARCH, KW_CPU
                                                    # KW_ARCH와 KW_CPU
if(NOT KW_ARCH STREQUAL "riscv")
  message(FATAL_ERROR "board \"${KW_BOARD}\" has a CPU of the architecture ${KW_ARCH}: use another file of cmake/toolchain/")
endif()

find_program(KW_CROSS_GCC NAMES riscv64-unknown-elf-gcc riscv32-unknown-elf-gcc riscv-none-elf-gcc)
find_program(KW_CROSS_OBJCOPY NAMES riscv64-unknown-elf-objcopy riscv32-unknown-elf-objcopy riscv-none-elf-objcopy)
find_program(KW_CROSS_OBJDUMP NAMES riscv64-unknown-elf-objdump riscv32-unknown-elf-objdump riscv-none-elf-objdump)
set(KW_CROSS_NAME riscv64-unknown-elf-gcc)
if(KW_CROSS_GCC)
  set(CMAKE_C_COMPILER ${KW_CROSS_GCC})
  set(CMAKE_ASM_COMPILER ${KW_CROSS_GCC})
endif()
