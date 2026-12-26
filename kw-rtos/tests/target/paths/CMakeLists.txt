# The cost of the ways that a program goes most often (paths.c, module.c), measured on the simulator and compared with
# tests/emu/paths/budgets.tsv. Every board that has rows there gets the image and the test: one with one core, one with
# several cores and the software lock between them, for each CPU.
set(runner ${KW_ROOT}/tests/emu/paths)
get_property(stub GLOBAL PROPERTY KW_EMU_STUB)
set(rows)
if(EXISTS ${runner}/budgets.tsv)                       # a copy of the tree may lack the runners
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${runner}/budgets.tsv)
  file(STRINGS ${runner}/budgets.tsv rows REGEX "^${KW_BOARD}\t")
endif()
if(NOT rows)
  return()
endif()

# The triggers are without their soft stage, which would add its line to the dispatch of all others (../trig measures it).
# No tick: nothing but the measured call runs. Without lock statistics and checks, which change the forms.
# A component, because the export step and the module have to find the two headers.
kw_component(paths_app SOURCES paths.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
kw_add_image(paths COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc module storage paths_app
             CONFIG KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_ARM_SYSTICK=0 KW_CFG_MODULES=1
                    KW_CFG_STORAGE=1 KW_CFG_EMMC=1 KW_CFG_SERIAL_RX_RING=64 KW_CFG_TRIG=1
             PIN KW_CFG_LOCK_STATS=0 KW_CFG_LOCK_DEBUG=0
             DT_OVERLAYS paths.overlay.dts EXPORTS kernel device serial flash watchdog app)
kw_add_module(paths_module FIRMWARE paths SOURCES module.c KIND app STACK 512 PRIO 2)
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS paths_module)
set(module ${CMAKE_CURRENT_BINARY_DIR}/paths_module)
set(run ${KW_PYTHON} -B ${runner}/test_paths.py ${KW_BOARD} ${stub} $<TARGET_FILE:paths.elf> ${module} --cc ${CMAKE_C_COMPILER})
add_test(NAME emu.paths COMMAND ${run})
add_test(NAME emu.paths_planted
         COMMAND ${KW_PYTHON} -B ${runner}/planted_paths.py ${KW_BOARD} ${stub} ${module} ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(emu.paths emu.paths_planted PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
# No function that only calls another one: in this image and in that of a complete firmware.
foreach(image paths smp_demo)
  add_test(NAME emu.thin_${image} COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwlint.py $<TARGET_FILE:${image}.elf>
           --isa ${KW_CPU_ISA} --cpu ${KW_CPU} --thin ${KW_ROOT}/tests/thin-allow.txt)
  set_tests_properties(emu.thin_${image} PROPERTIES LABELS emu TIMEOUT 60)
endforeach()
# The measurements as a table, and as the file from which target doc-paths of the host tree makes doc/generated/paths.md.
add_custom_target(path-report COMMAND ${run} --table --json ${CMAKE_BINARY_DIR}/paths.json --cpu ${KW_CPU} USES_TERMINAL VERBATIM)
add_dependencies(path-report paths paths_module kern_stub)
