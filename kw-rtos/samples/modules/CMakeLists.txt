# Example modules of the firmware modhost: two drivers, a program, a driver in two files.
kw_add_module(hello_drv    FIRMWARE modhost SOURCES hello_drv.c)
kw_add_module(shellcmd_drv FIRMWARE modhost SOURCES shellcmd_drv.c)
kw_add_module(counter_app  FIRMWARE modhost SOURCES counter_app.c)
kw_add_module(twofile_drv  FIRMWARE modhost SOURCES twofile_a.c twofile_b.c)
if(NOT TARGET hello_drv)                               # this board leaves modhost out
  return()
endif()
set(modules hello_drv shellcmd_drv counter_app twofile_drv)

# The modules in the firmware that they are made for: on the simulator of this tree (boards of the emu_m0 family), and in the
# emulator of the Python package unicorn, function by function (Cortex-M3).
if("emu_m0" IN_LIST KW_SOC_CHAIN)
  add_custom_target(test-modules
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/test_modules_m0.py --modhost $<TARGET_FILE:modhost.elf>
            --modules ${CMAKE_CURRENT_BINARY_DIR}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules modhost ${modules})
endif()
if(KW_CPU STREQUAL "cortex-m3")
  add_custom_target(test-modules-unicorn
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/emu_modules.py $<TARGET_FILE:modhost.elf> ${CMAKE_CURRENT_BINARY_DIR}
    USES_TERMINAL VERBATIM)
  add_dependencies(test-modules-unicorn modhost ${modules})
endif()
