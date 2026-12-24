# kw_add_module_v1(<name> <firmware> <source>...)
#
# Builds the loadable module <name>.kwm (target <name>) for one firmware
# image, in the old file format KWM1 of scripts/kwmod_v1.py: the loader
# reads no other. It goes when the loader reads the files of kw_add_module(). <firmware> is the target of a module host such as samples/modhost.
# Its properties say what the module is built against:
#   KW_ELF  the firmware ELF: it supplies the address of everything the
#           module calls, so the module is relinked whenever it changes
#   KW_SDK  interface library with the firmware's configuration and headers
function(kw_add_module_v1 name firmware)
  get_target_property(firmware_elf ${firmware} KW_ELF)
  get_target_property(sdk ${firmware} KW_SDK)
  set(kwmod ${KW_ROOT}/scripts/kwmod_v1.py)
  set(script ${KW_ROOT}/scripts/kwmod_v1.ld)
  set(kwm ${CMAKE_CURRENT_BINARY_DIR}/${name}.kwm)

  add_executable(${name}_elf ${ARGN})
  add_dependencies(${name}_elf ${firmware})
  set_target_properties(${name}_elf PROPERTIES
    OUTPUT_NAME ${name}
    LINK_DEPENDS "${script};${firmware_elf}")
  target_link_libraries(${name}_elf PRIVATE ${sdk} -lgcc)
  # Every reference is PC-relative or a plain 32-bit word.
  target_compile_options(${name}_elf PRIVATE
    -DKW_MODULE_BUILD=1 -mlong-calls -mword-relocations -fno-common
    -fno-unwind-tables -fno-asynchronous-unwind-tables)
  target_link_options(${name}_elf PRIVATE
    -nostdlib -nostartfiles -Wl,-q -Wl,-T${script}
    -Wl,--just-symbols=${firmware_elf} -Wl,--no-warn-rwx-segments)

  add_custom_command(
    OUTPUT ${kwm}
    COMMAND ${KW_PYTHON} -B ${kwmod} pack $<TARGET_FILE:${name}_elf>
            ${firmware_elf} -o ${kwm}
    DEPENDS ${name}_elf ${firmware_elf} ${kwmod}
    VERBATIM)
  add_custom_target(${name} ALL DEPENDS ${kwm})
endfunction()
