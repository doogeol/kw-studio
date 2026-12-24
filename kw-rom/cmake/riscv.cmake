# Toolchain file: GNU toolchain for RV32, bare metal. DRAFT: written without such a compiler at hand, never run.
# The CPU comes from the chip (KW_CPU in chips/<chip>/chip.cmake), never from the command line: KW_CPU_FLAGS is read
# again at every configuration, not kept in the cache.
include("${CMAKE_CURRENT_LIST_DIR}/chain.cmake")
if(NOT KW_CHIP OR NOT KW_BOARD)
    message(FATAL_ERROR "kw-rom: name a chip and a board, directories of chips/ and boards/: -DKW_CHIP=... -DKW_BOARD=...")
endif()
kw_chain(KW "${KW_CHIP}" "${KW_BOARD}")
if(NOT KW_ARCH STREQUAL "riscv")
    message(FATAL_ERROR "kw-rom: chip \"${KW_CHIP}\" is no RISC-V: use cmake/arm-none-eabi.cmake")
endif()

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv)
set(CMAKE_C_COMPILER riscv32-unknown-elf-gcc)
set(CMAKE_ASM_COMPILER riscv32-unknown-elf-gcc)
set(KW_CPU_FLAGS -march=${KW_CPU} -mabi=ilp32)

# The compiler check cannot link a program without start code and linker script. It runs this file again and needs the
# two names for that.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_CHIP KW_BOARD)

# Flags from the environment would change the bytes of the ROM.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{CPPFLAGS})
unset(ENV{LDFLAGS})
