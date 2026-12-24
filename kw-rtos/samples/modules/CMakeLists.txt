# Example modules (two drivers and an app), built against the modhost firmware: only on boards that build it.
if(NOT TARGET modhost)
  return()
endif()
set(names hello_drv counter_app shellcmd_drv)
set(kwms)
foreach(name IN LISTS names)
  kw_add_module_v1(${name} modhost ${name}.c)
  list(APPEND kwms ${CMAKE_CURRENT_BINARY_DIR}/${name}.kwm)
endforeach()

# modules: build them all and list their sizes.
add_custom_target(modules
  COMMAND ${CMAKE_COMMAND} "-DFILES=${kwms}"
          -P ${KW_ROOT}/cmake/script/file_sizes.cmake
  VERBATIM)
add_dependencies(modules ${names})

# test-modules-unicorn: load and run them in a Cortex-M3 emulator. This needs the
# 'unicorn' Python package; KW_PYTHON chooses the interpreter that has it.
get_target_property(modhost_elf modhost KW_ELF)
add_custom_target(test-modules-unicorn
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/emu_modules.py ${modhost_elf}
          ${CMAKE_CURRENT_BINARY_DIR}
  USES_TERMINAL VERBATIM)
add_dependencies(test-modules-unicorn modules)
