# One program with the real start code, linked with and without link-time optimisation: proves template, start contract,
# gates and simulator. Every core of the chip starts at the image, without the stub of ../kernel.
# 실제 시동 코드를 쓰는 한 프로그램을 링크 시 최적화를 켜고 끈 두 방식으로 링크한다. 템플릿, 시동 규약, 게이트, 시뮬레이터를
# 검증한다. ../kernel의 스텁 없이 칩의 모든 코어가 이미지에서 시작한다.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)   # the vector table refers to the kernel
    # 벡터 표가 커널을 참조한다
kw_add_image(layout     COMPONENTS ${components} SOURCES main.c)
kw_add_image(layout_lto COMPONENTS ${components} SOURCES main.c LTO ON)
foreach(image layout layout_lto)
  add_test(NAME emu.${image}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_layout.py $<TARGET_FILE:${image}.elf>)
  set_tests_properties(emu.${image} PROPERTIES LABELS emu TIMEOUT 120)
endforeach()
