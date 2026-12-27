# What the images of a cross-compiled board need, whatever toolchain file is in use.
# 사용하는 툴체인 파일과 관계없이 크로스 컴파일한 보드 이미지에 필요한 항목
kw_fixed_setting(KW_CROSS_COMPILE)

# The build tools beside the compiler. Everything else that reads an ELF is a script of this tree.
# 컴파일러 옆의 빌드 도구다. ELF를 읽는 다른 도구는 모두 이 트리의 스크립트다.
if(NOT CMAKE_OBJCOPY AND NOT KW_FRONT_END_ONLY)
  message(FATAL_ERROR "No objcopy beside ${CMAKE_C_COMPILER}")
endif()
if(NOT KW_GCC_NM AND NOT KW_FRONT_END_ONLY)
  message(FATAL_ERROR "The toolchain file ${CMAKE_TOOLCHAIN_FILE} does not set KW_GCC_NM: give -DKW_GCC_NM=<prefix>gcc-nm")
endif()

# An ELF file is <name>.elf. Without a suffix the ELF of a module would have the name of the target that
# packs it, which Ninja refuses.
# ELF 파일 이름은 <name>.elf다. 확장자가 없으면 모듈의 ELF가 이를 패킹하는 타깃과 이름이 같아져 Ninja가 거부한다.
set(CMAKE_EXECUTABLE_SUFFIX_C .elf)
