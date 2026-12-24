# modhost: a one-core firmware that accepts loadable modules.
#
# Until step F6 it is not an image of kw_add_image(): main.c brings reset code and board functions, link.ld the memory
# map, newlib the string functions, and there are no size budget and no checks of the ELF.
if("modhost" IN_LIST KW_BOARD_SKIP_IMAGES)
  message(STATUS "kw-rtos: image modhost is not built (KW_BOARD_SKIP_IMAGES)")
  return()
endif()

# The addresses in this image are the ABI of its modules, and they follow from the order of the objects: that of the
# components, so main.c is one, too.
kw_component(modhost_app SOURCES main.c KINDS firmware)
kw_add_objects(modhost KIND firmware
  COMPONENTS kernel fw work fs littlefs module shell arch_kernel modhost_app
  PIN        ${KW_PINS_ONE_CORE}
  DTS        none)
foreach(key OBJECTS TARGETS FLAGS INCLUDES)
  get_property(${key} GLOBAL PROPERTY KW_SET_modhost_${key})
endforeach()

# What a module of this firmware is compiled with: the flags of the set, its kw_autoconf.h included (public structs
# change size with the configuration), and modhost.h.
add_library(modhost_sdk INTERFACE)
target_include_directories(modhost_sdk INTERFACE ${INCLUDES} ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(modhost_sdk INTERFACE ${FLAGS})
target_link_options(modhost_sdk INTERFACE ${KW_CPU_FLAGS})

# The link line is written out: every object, in a fixed order, and no --gc-sections (modules may call any kernel
# function, so none may be dropped).
set(elf ${CMAKE_CURRENT_BINARY_DIR}/modhost.elf)
set(script ${CMAKE_CURRENT_SOURCE_DIR}/link.ld)
separate_arguments(more NATIVE_COMMAND "${CMAKE_EXE_LINKER_FLAGS}")
set(link ${CMAKE_C_COMPILER} ${KW_CPU_FLAGS} ${KW_USER_FLAGS} ${more} ${OBJECTS}
  -nostartfiles -Wl,-T${script} -lc -lgcc)

set(kwmod ${KW_ROOT}/scripts/kwmod.py)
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
