# The only place that knows CPU flags: one row per CPU kind of include/kw/cpu_kind.h.
# CPU 플래그는 여기에서만 관리한다. include/kw/cpu_kind.h의 CPU 종류마다 한 행이다.
#
# kw_cpu_select(<kind>)   before project(): sets KW_ARCH, KW_TOOLCHAIN, KW_CPU_FLAGS, KW_CPU_COMPATIBLE,
#                         KW_CPU_MULTILIB, KW_CPU_ISA, KW_CPU_ATTRS, KW_CPU_MACROS
# kw_cpu_check()          after project(): the compiler must select the multilib directory of the row
#                         and predefine its macros
# project() 전에 kw_cpu_select(<kind>)로 KW_ARCH, KW_TOOLCHAIN, KW_CPU_FLAGS, KW_CPU_COMPATIBLE, KW_CPU_MULTILIB, KW_CPU_ISA,
# KW_CPU_ATTRS, KW_CPU_MACROS를 설정한다. project() 뒤에 kw_cpu_check()로 컴파일러가 해당 행의 multilib 디렉터리를 선택하고
# 매크로를 미리 정의했는지 검사한다.
#
# COMPATIBLE: the core as the devicetree names it (kw_dts_generate() compares it with /cpus).
# ISA: instruction set for scripts/kwlint.py (v6m, v7m, v7m-fp, none).
# ATTRS: ARM build attributes, <tag>=<value>, or !<tag> for "must be absent" (6 Tag_CPU_arch,
#        7 Tag_CPU_arch_profile, 9 Tag_THUMB_ISA_use, 10 Tag_FP_arch, 27 Tag_ABI_HardFP_use, 28 Tag_ABI_VFP_args).
# MACROS: <name> = defined, <name>=<value>, !<name> = not defined.
# COMPATIBLE은 devicetree에 적힌 코어 이름이다(kw_dts_generate()가 /cpus와 비교). ISA는 scripts/kwlint.py용 명령 집합이다(v6m,
# v7m, v7m-fp, none). ATTRS는 ARM 빌드 속성으로 <tag>=<value> 또는 반드시 없어야 하는 경우 !<tag>로 쓴다(6 Tag_CPU_arch, 7
# Tag_CPU_arch_profile, 9 Tag_THUMB_ISA_use, 10 Tag_FP_arch, 27 Tag_ABI_HardFP_use, 28 Tag_ABI_VFP_args). MACROS에서 <name>은
# 정의됨, <name>=<value>는 값 지정, !<name>은 정의되지 않음을 뜻한다.
macro(kw_cpu_row kind)
  list(APPEND kw_cpu_kinds ${kind})
  if("${kind}" STREQUAL "${KW_CPU}")
    cmake_parse_arguments(kw_row "" "ARCH;TOOLCHAIN;COMPATIBLE;MULTILIB;ISA" "FLAGS;ATTRS;MACROS" ${ARGN})
    set(KW_ARCH         ${kw_row_ARCH})
    set(KW_TOOLCHAIN    ${kw_row_TOOLCHAIN})
    set(KW_CPU_FLAGS    ${kw_row_FLAGS})
    set(KW_CPU_COMPATIBLE "${kw_row_COMPATIBLE}")
    set(KW_CPU_MULTILIB "${kw_row_MULTILIB}")
    set(KW_CPU_ISA      ${kw_row_ISA})
    set(KW_CPU_ATTRS    ${kw_row_ATTRS})
    set(KW_CPU_MACROS   ${kw_row_MACROS})
  endif()
endmacro()

macro(kw_cpu_select kind)
  set(KW_CPU ${kind})
  set(kw_cpu_kinds)
  unset(KW_ARCH)
  kw_cpu_row(host          ARCH sim   TOOLCHAIN host          ISA none
             FLAGS -pthread -D_DEFAULT_SOURCE)     # with -std=c11 glibc hides the POSIX functions otherwise
                                                   # 이렇게 하지 않으면 -std=c11에서 glibc가 POSIX 함수를 숨긴다.
  kw_cpu_row(cortex-m0     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m0 ISA v6m    MULTILIB thumb/v6-m/nofp
             FLAGS -mcpu=cortex-m0 -mthumb                    ATTRS 6=12 7=77 9=1 !10
             MACROS __ARM_ARCH_6M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m0plus ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m0+ ISA v6m    MULTILIB thumb/v6-m/nofp
             FLAGS -mcpu=cortex-m0plus -mthumb                ATTRS 6=12 7=77 9=1 !10
             MACROS __ARM_ARCH_6M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m3     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m3 ISA v7m    MULTILIB thumb/v7-m/nofp
             FLAGS -mcpu=cortex-m3 -mthumb                    ATTRS 6=10 7=77 9=2 !10
             MACROS __ARM_ARCH_7M__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m4     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m4 ISA v7m    MULTILIB thumb/v7e-m/nofp
             FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=soft   ATTRS 6=13 7=77 9=2 !10 !28
             MACROS __ARM_ARCH_7EM__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m4f    ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m4 ISA v7m-fp MULTILIB thumb/v7e-m+fp/hard
             FLAGS -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16  ATTRS 6=13 7=77 9=2 10=6 27=1 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=4 __ARM_PCS_VFP)
  kw_cpu_row(cortex-m7     ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m    MULTILIB thumb/v7e-m/nofp
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=soft   ATTRS 6=13 7=77 9=2 !10 !28
             MACROS __ARM_ARCH_7EM__ __SOFTFP__ !__ARM_FP)
  kw_cpu_row(cortex-m7f    ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m-fp MULTILIB thumb/v7e-m+fp/hard
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16  ATTRS 6=13 7=77 9=2 10=8 27=1 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=4 __ARM_PCS_VFP)
  kw_cpu_row(cortex-m7fd   ARCH arm   TOOLCHAIN arm-none-eabi COMPATIBLE arm,cortex-m7 ISA v7m-fp MULTILIB thumb/v7e-m+dp/hard
             FLAGS -mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-d16     ATTRS 6=13 7=77 9=2 10=8 !27 28=1
             MACROS __ARM_ARCH_7EM__ __ARM_FP=14 __ARM_PCS_VFP)
  kw_cpu_row(rv32imc       ARCH riscv TOOLCHAIN riscv COMPATIBLE riscv ISA none
      # xPack GCC 15.2 selects rv32imc/ilp32. Layouts vary among toolchains.
      # xPack GCC 15.2는 rv32imc/ilp32를 선택한다. 경로는 도구 모음마다 다르다.
             FLAGS -march=rv32imc_zicsr_zifencei -mabi=ilp32
             MACROS __riscv __riscv_xlen=32 __riscv_compressed !__riscv_atomic)
  if(NOT DEFINED KW_ARCH)
    message(FATAL_ERROR "No CPU kind '${kind}'. cmake/kw_cpu.cmake knows: ${kw_cpu_kinds}")
  endif()
  if(KW_FRONT_END_ONLY)                            # the host clang as a parser (cmake/toolchain/riscv.cmake)
                                                   # 호스트 clang을 파서로 쓴다(cmake/toolchain/riscv.cmake).
    list(PREPEND KW_CPU_FLAGS --target=riscv32-unknown-elf)
  endif()
endmacro()

# The oldest arm-none-eabi-gcc that this tree is built and tested with (doc/BUILD.md). The same number stands in cmake/module.cmake,
# which works without this file, and in scripts/kwcli/doctor.py; tests/tools/test_kw_doctor.py compares them.
# 이 트리를 빌드하고 테스트한 arm-none-eabi-gcc의 가장 오래된 버전이다(doc/BUILD.md). 이 파일 없이 동작하는 cmake/module.cmake와
# scripts/kwcli/doctor.py에도 같은 번호가 있다. tests/tools/test_kw_doctor.py가 비교한다.
set(KW_GCC_OLDEST 10.3)

function(kw_cpu_check)
  if(KW_ARCH STREQUAL "arm" AND CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS KW_GCC_OLDEST)
    message(FATAL_ERROR "${CMAKE_C_COMPILER} is GCC ${CMAKE_C_COMPILER_VERSION}, which is too old: kw-rtos needs "
                        "arm-none-eabi-gcc ${KW_GCC_OLDEST} or later. -DKW_CROSS_COMPILE=/path/to/bin/arm-none-eabi- chooses "
                        "another one; use a new build directory for it.")
  endif()
  if(KW_CPU_MULTILIB AND NOT KW_FRONT_END_ONLY)
    execute_process(COMMAND ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} -print-multi-directory
                    OUTPUT_VARIABLE dir OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_VARIABLE err RESULT_VARIABLE rc)
    if(rc OR NOT dir STREQUAL KW_CPU_MULTILIB)
      message(FATAL_ERROR "${KW_CPU}: ${CMAKE_C_COMPILER} selects the library directory '${dir}' ${err}, "
                          "cmake/kw_cpu.cmake expects '${KW_CPU_MULTILIB}'. This toolchain has no library for the CPU.")
    endif()
  endif()
  if(KW_CPU_MACROS)
    execute_process(COMMAND ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} -E -dM -x c /dev/null
                    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE rc)
    if(rc)
      message(FATAL_ERROR "${KW_CPU}: ${CMAKE_C_COMPILER} does not accept ${KW_CPU_FLAGS}:\n${err}")
    endif()
    foreach(want ${KW_CPU_MACROS})
      if(want MATCHES "^!(.*)")
        set(name "${CMAKE_MATCH_1}")
        if(out MATCHES "#define ${name} ")
          message(FATAL_ERROR "${KW_CPU}: the compiler defines ${name}, which this CPU kind must not have")
        endif()
      else()
        string(REPLACE "=" " " text "${want}")
        if(NOT out MATCHES "#define ${text}[ \n]")
          message(FATAL_ERROR "${KW_CPU}: the compiler does not define ${want}: wrong flags or wrong toolchain")
        endif()
      endif()
    endforeach()
  endif()
endfunction()
