# The C start code of ARMv7-M images on the simulator, as every kind of image: the program and the checks of the layout
# test; run_layout.py --start also checks that each core has its own stack and has installed the vector table.
#
# Until step F4 gives arch/arm a start code for ARMv6-M, start.c compiles that of ARMv7-M for the simulated CPU, which
# has VTOR here: a Cortex-M0+. The boot images are for one core, and this start code does not park the others.
foreach(kind bl0 bl1 firmware)
  kw_add_image(start_${kind} KIND ${kind} COMPONENTS libc SOURCES start.c ../layout/main.c LINT_CPU cortex-m0plus)
  add_test(NAME emu.start_${kind}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_layout.py --start
            --facts ${CMAKE_BINARY_DIR}/images/start_${kind}/gen/devicetree_facts.h
            --image $<TARGET_FILE:start_${kind}.elf>)
  set_tests_properties(emu.start_${kind} PROPERTIES LABELS emu TIMEOUT 120)
endforeach()
