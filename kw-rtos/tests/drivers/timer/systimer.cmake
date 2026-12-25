# The time base of the kernel on a timer device (kw/systimer.h).
set(models ${KW_ROOT}/tests/models)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(hw ${models}/xtimer_model.c ${models}/clk_reg_model.c ${models}/kw_regfile.c)
set(dts DTS full DT_OVERLAYS ${dir}/systimer.overlay.dts)

# On the stand-in of the kernel: exact times. 1000 counts per tick, 1024, and the tick instead of the tickless clock.
set(stub VARIANTS c01 COMPONENTS arch soc SOURCES test_systimer.c ${hw} ${KW_TEST_STUB_KERNEL} ${dts})
kw_add_host_test(drivers_systimer ${stub})
kw_add_host_test(drivers_systimer_shift ${stub} ${dir}/rate1024.overlay.dts)
kw_add_host_test(drivers_systimer_tick ${stub} CONFIG KW_CFG_TICK_FROM_SYSTIMER=1)
# Devices that cannot keep time stop the boot.
kw_add_host_test(drivers_systimer_bad ${stub} ${dir}/rate_bad.overlay.dts DEFINES RATE_BAD)
kw_add_host_test(drivers_systimer_plain ${stub} ${dir}/plain.overlay.dts CONFIG KW_CFG_TICK_FROM_SYSTIMER=1 DEFINES PLAIN)

# The kernel on it, instead of the clock of the simulation; and the suites of the kernel.
set(kernel COMPONENTS kernel work arch arch_kernel arch_common soc ${dts})
set(suites ${KW_ROOT}/tests/kernel)
set(counted KW_SIM_CLOCK_FROM_SOC KW_SIM_CLOCK_START=counted_start)
kw_add_host_test(systimer_kernel VARIANTS c01t c04t c04t-swlock ${kernel} DEFINES ${counted}
  SOURCES test_systimer_kernel.c ${hw} ${KW_TEST_POOL})
foreach(suite kernel ipc)
  set(files ${suites}/test_${suite}.c systimer_boot.c ${hw} ${KW_TEST_POOL})
  kw_add_host_test(systimer_suite_${suite} VARIANTS c01t c04t ${kernel} DEFINES KW_SIM_CLOCK_FROM_SOC SOURCES ${files})
  kw_add_host_test(systimer_tick_suite_${suite} VARIANTS c01 ${kernel} CONFIG KW_CFG_TICK_FROM_SYSTIMER=1 SOURCES ${files})
endforeach()

# Readers against a writer that stands still for a while between the two halves of a new epoch: they have to try again. And
# the negative control, readers that do not look at the sequence number.
include(${KW_ROOT}/tests/drivers/planted.inc)
set(slow ${kernel} DEFINES ${counted} SOURCES test_systimer_kernel.c ${hw} ${KW_TEST_POOL})
set(mark "st.mark += n * st.cpt")
set(late_mark "kw_smp_mb(); for (volatile uint32_t w = 0; w < 20000u; w++) { } st.mark += n * st.cpt")
kw_add_host_test(systimer_kernel_slow VARIANTS c04t ${slow})
kw_planted_defect(host_systimer_kernel_slow_c04t drivers/timer/timer_sys.c "${mark}" "${late_mark}")
kw_add_host_test(systimer_kernel_control VARIANTS c04t ${slow} EXPECT FAIL)
kw_planted_defect(host_systimer_kernel_control_c04t drivers/timer/timer_sys.c "${mark}" "${late_mark}"
  "while ((s & 1u) != 0u || s != kw_atomic_get(&st.seq))" "while (s == UINT32_MAX)")
