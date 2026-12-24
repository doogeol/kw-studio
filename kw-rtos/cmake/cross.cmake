# What the images of a cross-compiled board need, whatever toolchain file is in use.
kw_fixed_setting(KW_CROSS_COMPILE)

# The build tools beside the compiler. Everything else that reads an ELF is a script of this tree.
if(NOT CMAKE_OBJCOPY AND NOT KW_FRONT_END_ONLY)
  message(FATAL_ERROR "No objcopy beside ${CMAKE_C_COMPILER}")
endif()
if(NOT KW_GCC_NM AND NOT KW_FRONT_END_ONLY)
  message(FATAL_ERROR "The toolchain file ${CMAKE_TOOLCHAIN_FILE} does not set KW_GCC_NM: give -DKW_GCC_NM=<prefix>gcc-nm")
endif()

# An ELF file is <name>.elf. Without a suffix the ELF of a module would have the name of the target that
# packs it, which Ninja refuses.
set(CMAKE_EXECUTABLE_SUFFIX_C .elf)
