# Toolchain file: GNU toolchain for RV32, bare metal. DRAFT: written without such a compiler at hand, never run.
# The CPU comes from the SoC of the board (KW_CPU in soc/<soc>/soc.cmake), never from the command line: KW_CPU_FLAGS is
# read again at every configuration, not kept in the cache.
include("${CMAKE_CURRENT_LIST_DIR}/../kw_chain.cmake")
if(NOT KW_BOARD)
    message(FATAL_ERROR "kw-rom: name a board, a directory of boards/: -DKW_BOARD=...")
endif()
kw_chain(KW "${KW_BOARD}")
if(NOT KW_ARCH STREQUAL "riscv")
    message(FATAL_ERROR "kw-rom: SoC \"${KW_SOC}\" is no RISC-V: use cmake/toolchain/arm-none-eabi.cmake")
endif()

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv)
set(CMAKE_C_COMPILER riscv32-unknown-elf-gcc)
set(CMAKE_ASM_COMPILER riscv32-unknown-elf-gcc)
# Nothing sets gp: no small data and no relaxation, so that no access can become relative to it (the linker: CMakeLists.txt).
set(KW_CPU_FLAGS -march=${KW_CPU} -mabi=ilp32 -msmall-data-limit=0 -mno-relax)

# The compiler check cannot link a program without start code and linker script. It runs this file again and needs the
# name for that.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_BOARD)

# Flags from the environment would change the bytes of the ROM.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{CPPFLAGS})
unset(ENV{LDFLAGS})
