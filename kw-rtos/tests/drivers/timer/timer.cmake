# Class timer and its driver xtimer.
set(models ${KW_ROOT}/tests/models)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(hw ${models}/xtimer_model.c ${models}/clk_reg_model.c ${models}/kw_regfile.c)

# On the stand-in of the kernel: one host thread, the counter passes a value at an exact place.
set(stub VARIANTS c01 COMPONENTS arch soc DTS full SOURCES test_timer.c ${hw} ${KW_TEST_STUB_KERNEL}
    DT_MODULES timmod CONFIG KW_CFG_DRIVER_MODULES=1 KW_CFG_MODULES=1
    DT_OVERLAYS ${dir}/timer.overlay.dts ${dir}/loadable.overlay.dts)
kw_add_host_test(drivers_timer ${stub})
# On a derived chip whose timer lies elsewhere, behind another gate.
kw_add_host_test(drivers_timer_moved ${stub} ${KW_ROOT}/tests/drivers/derived/moved_timer.overlay.dts)

# On the kernel: a cancel from one core while the callback runs on another.
set(kernel COMPONENTS kernel work arch arch_kernel arch_common soc DTS full)
kw_add_host_test(drivers_timer_kernel VARIANTS c02 c04 c02-swlock ${kernel} SOURCES test_timer_kernel.c ${hw} ${KW_TEST_POOL}
  DT_OVERLAYS ${dir}/systimer.overlay.dts)

# Negative controls. The match is dropped before the new compare value is written: an old alarm that comes in between looks
# like the new one. A cancel that does not wait for the callback. And a cancel in the callback that ends the wait of a thread's cancel.
include(${KW_ROOT}/tests/drivers/planted.inc)
kw_add_host_test(drivers_timer_control ${stub} EXPECT FAIL)
kw_planted_defect(host_drivers_timer_control_c01 drivers/timer/xtimer.c
  "wr(base, XTIMER_CMP, count);\n        wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);"
  "wr(base, XTIMER_STATUS, XTIMER_STATUS_MATCH);\n        wr(base, XTIMER_CMP, count);")
kw_add_host_test(drivers_timer_kernel_control VARIANTS c02 ${kernel} EXPECT FAIL SOURCES test_timer_kernel.c ${hw} ${KW_TEST_POOL}
  DT_OVERLAYS ${dir}/systimer.overlay.dts)
kw_planted_defect(host_drivers_timer_kernel_control_c02 drivers/timer/xtimer.c "while (busy != 0u)" "while (0)")
kw_add_host_test(drivers_timer_mark_control VARIANTS c02 ${kernel} EXPECT FAIL SOURCES test_timer_kernel.c ${hw} ${KW_TEST_POOL}
  DT_OVERLAYS ${dir}/systimer.overlay.dts)
kw_planted_defect(host_drivers_timer_mark_control_c02 drivers/timer/xtimer.c "if (busy != 0u)\n        d->cancelling = 1;"
  "d->cancelling = (uint8_t)busy;")
