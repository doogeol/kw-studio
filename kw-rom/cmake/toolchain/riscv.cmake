# Toolchain file: GNU toolchain for RV32, bare metal. DRAFT: written without such a compiler at hand, never run.
# The CPU comes from the SoC of the board (KW_CPU in soc/<soc>/soc.cmake), never from the command line: KW_CPU_FLAGS is
# read again at every configuration, not kept in the cache.
# 베어메탈 RV32용 GNU 툴체인 파일이다. 해당 컴파일러 없이 작성하고 실행해 본 적 없는 초안(DRAFT)이다. CPU는 명령줄에서 받지 않고
# 보드의 SoC(soc/<soc>/soc.cmake의 KW_CPU)에서 가져온다. KW_CPU_FLAGS는 캐시에 보관하지 않고 구성을 실행할 때마다 다시 읽는다.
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
# gp를 설정하는 코드가 없어 small data와 완화를 끈다. 어떤 접근도 gp 기준 상대 주소가 돼서는 안 된다(링커 설정은 CMakeLists.txt
# 참고).
set(KW_CPU_FLAGS -march=${KW_CPU} -mabi=ilp32 -msmall-data-limit=0 -mno-relax)

# The compiler check cannot link a program without start code and linker script. It runs this file again and needs the
# name for that.
# 컴파일러 검사는 시작 코드와 링커 스크립트 없이 프로그램을 링크할 수 없다. 검사할 때 이 파일을 다시 실행하므로 이름이 필요하다.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KW_BOARD)

# Flags from the environment would change the bytes of the ROM.
# 환경에서 플래그를 가져오면 ROM 바이트가 달라진다.
unset(ENV{CFLAGS})
unset(ENV{ASMFLAGS})
unset(ENV{CPPFLAGS})
unset(ENV{LDFLAGS})
