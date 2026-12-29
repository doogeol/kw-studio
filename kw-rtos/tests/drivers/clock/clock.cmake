# Class clock and its driver clk_reg.
# clock 클래스와 clk_reg 드라이버
set(models ${KW_ROOT}/tests/models)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})

# On the stand-in of the kernel: one host thread, faults and interrupts at exact places.
# 커널 대역에서는 호스트 스레드 하나로 정확한 위치에 오류와 인터럽트를 발생시킨다.
set(stub VARIANTS c01 COMPONENTS arch soc DTS full)
set(cases ${stub} EXTRA_DEVICE clock SOURCES test_clock.c clock_cases.c ${models}/clk_reg_model.c ${KW_TEST_STUB_KERNEL}
    DT_OVERLAYS ${dir}/clock.overlay.dts ${dir}/loadable.overlay.dts DT_MODULES clkmod CONFIG KW_CFG_DRIVER_MODULES=1)
kw_add_host_test(drivers_clock ${cases})

# On the kernel: the same cases, and threads on several cores.
# 커널에서는 같은 케이스와 여러 코어에 걸친 스레드를 시험한다.
kw_add_host_test(drivers_clock_kernel VARIANTS c01 c02 c04 c04t c02-swlock
  EXTRA_DEVICE clock SOURCES test_clock_kernel.c clock_cases.c ${models}/clk_reg_model.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc
  DTS full DT_OVERLAYS ${dir}/clock.overlay.dts)

# Clock tables of a derived chip.
# 파생 칩의 클록 표
kw_add_host_test(drivers_clock_derived ${stub} SOURCES test_clock_derived.c ${models}/clk_reg_model.c ${KW_TEST_STUB_KERNEL}
  DT_OVERLAYS ${dir}/clock.overlay.dts ${dir}/derived.overlay.dts)

# The clock hook of a board; its negative control reprograms the PLL while the CPU may run from it.
# 보드의 클록 훅을 시험한다. 음성 대조군은 CPU가 PLL로 실행 중일 수 있는데도 PLL을 다시 설정한다.
set(hook ${stub} SOURCES test_clock_hook.c ${models}/clk_reg_model.c ${KW_TEST_STUB_KERNEL} DT_OVERLAYS ${dir}/hook.overlay.dts
    CONFIG KW_CFG_BOARD_CLOCK_INIT=1 KW_CFG_CPU_HZ=48000000)
kw_add_host_test(drivers_clock_hook ${hook})
kw_add_host_test(drivers_clock_hook_control ${hook} EXPECT FAIL DEFINES HOOK_KEEPS_SOURCE)

# Negative control: clk_reg without its lock. A handler that comes between the read and the write of a register loses a gate.
# 음성 대조군은 잠금을 뺀 clk_reg다. 레지스터 읽기와 쓰기 사이에 핸들러가 실행되면 게이트 하나의 변경이 사라진다.
set(driver ${KW_ROOT}/drivers/clock/clk_reg.c)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${driver})
file(READ ${driver} text)
string(REPLACE "kw_drv_spin_lock(&d->lock)" "((void)d, 0u)" defect "${text}")
string(REPLACE "kw_drv_spin_unlock(&d->lock, key)" "(void)key" defect "${defect}")
if(defect STREQUAL text)
  message(FATAL_ERROR "no lock in ${driver}: adapt the planted defect")
endif()
file(CONFIGURE OUTPUT clk_reg_no_lock.c CONTENT "${defect}" @ONLY)
kw_add_host_test(drivers_clock_control ${cases} EXPECT FAIL)
get_target_property(files host_drivers_clock_control_c01.normal SOURCES)
if(NOT driver IN_LIST files)
  message(FATAL_ERROR "drivers_clock_control: no source ${driver}")
endif()
list(REMOVE_ITEM files ${driver})
set_property(TARGET host_drivers_clock_control_c01.normal PROPERTY SOURCES ${files} ${CMAKE_CURRENT_BINARY_DIR}/clk_reg_no_lock.c)
