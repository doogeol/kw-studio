# One program with the real start code, linked with and without link-time optimisation: proves template, start contract,
# gates and simulator. Every core of the chip starts at the image, without the stub of ../kernel.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)   # the vector table refers to the kernel
kw_add_image(layout     COMPONENTS ${components} SOURCES main.c)
kw_add_image(layout_lto COMPONENTS ${components} SOURCES main.c LTO ON)
foreach(image layout layout_lto)
  add_test(NAME emu.${image}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_layout.py $<TARGET_FILE:${image}.elf>)
  set_tests_properties(emu.${image} PROPERTIES LABELS emu TIMEOUT 120)
endforeach()
