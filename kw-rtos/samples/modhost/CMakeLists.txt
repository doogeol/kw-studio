# modhost: a one-core firmware that accepts loadable modules.
#
# Until step F6 it is not an image of kw_add_image(): it has no reset code and no vector table (tests/emu/emu_modules.py
# calls its functions one by one), link.ld has the memory map, newlib the string functions, and there are no size budget
# and no checks of the ELF.
if("modhost" IN_LIST KW_BOARD_SKIP_IMAGES)
  message(STATUS "kw-rtos: image modhost is not built (KW_BOARD_SKIP_IMAGES)")
  return()
endif()

# The addresses in this image are the ABI of its modules, and they follow from the order of the objects: that of the
# components, so main.c is one, too. Component arch is not used: its reset code needs the linker script of the other
# images. The handler stack and the delay of kw_arm_boot.c come along.
kw_component(modhost_app SOURCES main.c ${KW_ROOT}/arch/arm/kw_arm_boot.c)
kw_add_objects(modhost
  COMPONENTS kernel fw work fs littlefs module crc shell fmt err arch_kernel arch_common modhost_app
  PIN        ${KW_PINS_ONE_CORE} KW_CFG_DRIVER_MODEL=0 KW_CFG_DRIVER_MODULES=0
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1
  DTS        none)
foreach(key OBJECTS TARGETS FLAGS INCLUDES)
  get_property(${key} GLOBAL PROPERTY KW_SET_modhost_${key})
endforeach()
# This link drops nothing, so every reference must resolve. main.c uses no device: the driver core stays out, because it
# refers to interrupt line functions of the architecture that this image does not have. The modules, still in the old file
# format, are built all the same; the loader refuses them.
list(TRANSFORM OBJECTS REPLACE "^(.+)$" "$<FILTER:\\1,EXCLUDE,/drivers/core/>")

# What a module of this firmware is compiled with: the flags of the set, its kw_autoconf.h included (public structs
# change size with the configuration), and modhost.h.
add_library(modhost_sdk INTERFACE)
target_include_directories(modhost_sdk INTERFACE ${INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(modhost_sdk INTERFACE ${FLAGS})
target_link_options(modhost_sdk INTERFACE ${KW_CPU_FLAGS})

# The link line is written out: every object, in a fixed order, and no --gc-sections (modules may call any kernel
# function, so none may be dropped). __aeabi_ldivmod: signed 64-bit division, which the example modules need and nothing
# in this image does; a module with a copy of its own would branch from it to the rest of libgcc here, out of reach.
set(elf ${CMAKE_CURRENT_BINARY_DIR}/modhost.elf)
set(script ${CMAKE_CURRENT_SOURCE_DIR}/link.ld)
separate_arguments(more NATIVE_COMMAND "${CMAKE_EXE_LINKER_FLAGS}")
set(link ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} ${KW_USER_FLAGS} ${more} ${OBJECTS}
  -nostartfiles -Wl,-T${script} -Wl,--undefined=__aeabi_ldivmod -lc -lgcc)

set(kwmod ${KW_ROOT}/scripts/kwmod_v1.py)
set(build_id_script ${KW_ROOT}/cmake/script/build_id.cmake)
set(build_id ${CMAKE_COMMAND} -DPYTHON=${KW_PYTHON} -DKWMOD=${kwmod})

# Linked twice: the build ID is derived from the first link and attached as an absolute symbol, which cannot move
# anything.
add_custom_command(
  OUTPUT ${elf}
  BYPRODUCTS ${elf}.pass1 ${elf}.id
  COMMAND ${link} -Wl,--defsym=kw_build_id_sym=0 -o ${elf}.pass1
  COMMAND ${build_id} -DELF=${elf}.pass1 -DWRITE=${elf}.id -P ${build_id_script}
  COMMAND ${link} @${elf}.id -o ${elf}
  COMMAND ${build_id} -DELF=${elf} -DCHECK=${elf}.id -P ${build_id_script}
  DEPENDS ${TARGETS} ${OBJECTS} ${script} ${kwmod} ${build_id_script}
  COMMENT "Linking modhost.elf (two passes)"
  COMMAND_EXPAND_LISTS VERBATIM)

# What kw_add_module() builds a module of this firmware against.
add_custom_target(modhost ALL DEPENDS ${elf})
set_target_properties(modhost PROPERTIES KW_ELF ${elf} KW_SDK modhost_sdk)
