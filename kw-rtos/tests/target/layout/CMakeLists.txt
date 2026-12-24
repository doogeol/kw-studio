# One program linked as each kind of image: proves template, start contract, gates and simulator.
# start.S stands for the architecture's start code until step F4 delivers it for ARMv6-M.
foreach(kind bl0 bl1 firmware)
  kw_add_image(layout_${kind} KIND ${kind} COMPONENTS libc SOURCES main.c start.S)
  add_test(NAME emu.layout_${kind}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_layout.py
            --facts ${CMAKE_BINARY_DIR}/images/layout_${kind}/gen/devicetree_facts.h
            --image $<TARGET_FILE:layout_${kind}.elf>)
  set_tests_properties(emu.layout_${kind} PROPERTIES LABELS emu TIMEOUT 120)
endforeach()
