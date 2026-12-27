# Test firmware for the machines of QEMU (boards qemu_*): one Cortex-M3, M4 or M7 core. The programs are those of
# ../kernel and ../layout, which run on scripts/kwemu as well, and some that need ARMv7-M. Runner: tests/emu/qemu/.
#
# QEMU is optional: without it the images are built all the same, and no test is registered.
find_program(KW_QEMU_ARM qemu-system-arm)
mark_as_advanced(KW_QEMU_ARM)
if(NOT KW_QEMU_ARM)
  message(STATUS "kw-rtos: no qemu-system-arm: the test firmware is built, but the tests qemu.* are left out")
endif()
# The machine stands in the runner of the board, once: kw run and the tests start the same one.
if(NOT KW_RUNNER_RUN MATCHES "-M ([a-z0-9-]+)")
  message(FATAL_ERROR "Board ${KW_BOARD}: KW_RUNNER_RUN names no machine (-M ...)")
endif()
set(machine ${CMAKE_MATCH_1})

# What differs with the chip. MPS2: programs that drive a timer of the CMSDK themselves, that load modules into code RAM or that
# move the image within it. The STM32F205 has other timers, and its "code RAM" is flash.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
set(start ${components})                            # of the programs that have the hooks of soc and board themselves
if("mps2" IN_LIST KW_SOC_CHAIN)
  set(MPS2 ON)
  set(bench bench.overlay.dts)
  set(line KW_DT_TIMER0_IRQ)
  set(clock_hz 25000000)
  set(fast_hz 6000000)
  set(level_1 0x20)                                 # 3 bits of priority
else()
  set(MPS2 OFF)
  set(bench bench_stm32.overlay.dts)
  set(line KW_DT_TIM2_IRQ)
  set(clock_hz 120000000)
  set(fast_hz 28800000)
  set(level_1 0x10)                                 # 4 bits
  add_compile_definitions(TEST_NO_BUS_ERRORS)       # QEMU lets every access of this machine pass: ../kernel/test_image.h
  list(APPEND components board)                     # the clock hook
endif()
# A tick every 6000 cycles of the 25 MHz of the MPS2, or as long on another chip: 7500 instructions with shift=5 of the runner;
# threads of one priority change at every tick.
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=${fast_hz} KW_CFG_HANDLER_STACK_SIZE=512 KW_CFG_TIME_SLICE_TICKS=1)

# qemu_image(<name> <source>... [DEFINES <macro>[=<value>]...] [<arguments of kw_add_image>])
#   The program with bench.c: TEST_LINE is the line of the first timer.
function(qemu_image name)
  cmake_parse_arguments(A "" "" "DEFINES;CONFIG;DT_OVERLAYS" ${ARGN})
  kw_add_image(${name} COMPONENTS ${components}
    SOURCES ${A_UNPARSED_ARGUMENTS} bench.c CONFIG ${small} ${A_CONFIG} PIN ${KW_PINS_ONE_CORE}
    DT_OVERLAYS ${bench} ${A_DT_OVERLAYS})
  qemu_defines(${name} TEST_LINE=${line} ${A_DEFINES})
endfunction()

# qemu_defines(<image> <macro>[=<value>]...): for every source of the image
function(qemu_defines image)
  get_property(targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE ${ARGN})
  endforeach()
endfunction()

# One test of each kind: target check-qemu-quick, a second of CPU for each board.
set(quick kern_app kern_faults_0 kern_mask_basepri kern_fpu kern_edge kern_app_guard kern_suite_kernel layout kern_lib kern_drv)

# qemu_test(<name> <image> [<argument of run_qemu.py>...])
function(qemu_test name image)
  if(image IN_LIST KW_BOARD_SKIP_IMAGES)              # board.cmake says why
    return()
  endif()
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES ${image})
  set(labels qemu)
  if(name IN_LIST quick)
    list(APPEND labels qemu-quick)
    set_property(GLOBAL APPEND PROPERTY KW_QEMU_QUICK_IMAGES ${image})
  endif()
  if(KW_QEMU_ARM)
    add_test(NAME qemu.${name}
      COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/run_qemu.py ${machine} $<TARGET_FILE:${image}.elf> ${ARGN})
    set_tests_properties(qemu.${name} PROPERTIES LABELS "${labels}" TIMEOUT 1200 SKIP_RETURN_CODE 77 RESOURCE_LOCK kw_qemu)
  endif()
endfunction()

set(suite ${KW_PROFILE_TEST})
list(FILTER suite EXCLUDE REGEX "KW_CFG_(FW|SHELL|FS|MODULES)")
# suite_image(<name> <source>... <arguments of kw_add_image>): a suite with the harness. suite_test(<name> <n> [<argument>...]):
# n tests ran, or more: the number at the time of writing, so that none gets lost. suite.c compares with the list of the suite
function(suite_image name)
  kw_add_image(${name} COMPONENTS ${components} fmt SOURCES suite.c ${ARGN} PIN ${KW_PINS_ONE_CORE}
    DT_OVERLAYS ${bench})
  get_property(targets GLOBAL PROPERTY KW_SET_${name}_TARGETS)
  foreach(target ${targets})
    target_include_directories(${target} BEFORE PRIVATE suite ${KW_ROOT}/tests/harness)
    target_compile_options(${target} PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/suite/suite.h"
                           "$<$<COMPILE_LANGUAGE:C>:-Wno-type-limits;-Wno-format>")     # comparisons with the number of cores, here 1
  endforeach()
endfunction()
macro(suite_test name tests)
  math(EXPR less "${tests} - 1")
  qemu_test(${name} ${name} shift=5,7 "expect=kw_test_failures:0,kw_test_checks:>50,tests_run:>${less}" ${ARGN})
endmacro()
# ---- the heap. KW_QEMU_HEAP_ONLY: nothing else, for the boards of ../heap/boards (tests/tools/test_heap_boards.py)
include(../heap/images.cmake)
if(KW_QEMU_HEAP_ONLY)
  return()
endif()

# ---- the whole kernel, with ticks on different instructions
qemu_image(kern_app ../kernel/app.c)
qemu_test(kern_app kern_app shift=5,6,7 expect=started:1,stage:3,lines_seen:3)

# ---- faults: every kind with its record, and its ends (faults.c)
set(ends 0 1 2 3 4 6 7)
set(basepri_ends 1 2 3 6)
if(NOT MPS2)                                        # all others begin with bus errors
  set(ends 7)
  set(basepri_ends)
endif()
foreach(last ${ends})
  set(config)
  set(least 10)
  if(last EQUAL 2)
    set(config CONFIG KW_CFG_DRIVER_MODEL=0)        # the program has the handler of the line
  elseif(last EQUAL 7)
    set(least 0)                                    # this one ends in main()
  endif()
  qemu_image(kern_faults_${last} faults.c DEFINES LAST=${last} ${config})
  qemu_test(kern_faults_${last} kern_faults_${last} expect=kinds:>${least},failed_at:0)
endforeach()
if(KW_CPU_ISA STREQUAL "v7m-fp")
  # A CPU with an FPU that the firmware switches off, an earlier stage had it on: an FP instruction is a fault of the thread.
  qemu_image(kern_faults_nofpu faults.c DEFINES LAST=0 CONFIG KW_CFG_FPU=0)
  qemu_test(kern_faults_nofpu kern_faults_nofpu entry=bench_entry expect=kinds:12,failed_at:0)
endif()

# ---- the kernel masks with BASEPRI instead of PRIMASK: all levels of the devicetree but 0
set(basepri KW_CFG_KERNEL_IRQ_PRIO=${level_1})
qemu_image(kern_app_basepri ../kernel/app.c CONFIG ${basepri})
qemu_test(kern_app_basepri kern_app_basepri shift=5,6,7 expect=started:1,stage:3,lines_seen:3)
foreach(last ${basepri_ends})
  set(config CONFIG ${basepri})
  if(last EQUAL 2)
    list(APPEND config KW_CFG_DRIVER_MODEL=0)
  endif()
  qemu_image(kern_faults_basepri_${last} faults.c DEFINES LAST=${last} ${config})
  qemu_test(kern_faults_basepri_${last} kern_faults_basepri_${last} expect=kinds:>11,failed_at:0)
endforeach()
if(MPS2)
  # What is masked, with either register, and with the form for the erratum of early Cortex-M7.
  qemu_image(kern_mask_primask mask.c CONFIG KW_CFG_DRIVER_MODEL=0)
  qemu_image(kern_mask_basepri mask.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_KERNEL_IRQ_PRIO=0x60)
  qemu_image(kern_mask_erratum mask.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_KERNEL_IRQ_PRIO=0x60 KW_CFG_ARM_M7_BASEPRI_ERRATUM=1)
  foreach(kind primask basepri erratum)
    qemu_test(kern_mask_${kind} kern_mask_${kind} shift=4,5,6 expect=failed_at:0,rounds:2000)
  endforeach()
endif()

# ---- FP registers of threads and handlers
if(KW_CPU_ISA STREQUAL "v7m-fp")
  set(fpu KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=2048)
  qemu_image(kern_fpu fpu.c CONFIG ${fpu})
  qemu_image(kern_fpu_basepri fpu.c CONFIG ${fpu} ${basepri})
  foreach(image kern_fpu kern_fpu_basepri)
    qemu_test(${image} ${image} shift=5,6,7 expect=failed_at:0,lost:0,nested:+,kills:20)
  endforeach()
endif()

# ---- the stack guard (MPU): threads that overflow, and one that has just too little left for a switch
set(guard KW_CFG_MPU_STACK_GUARD=1 KW_CFG_IDLE_STACK_SIZE=256)
set(highest 104)                                    # bytes above the bottom of the stack: guard, its alignment, one push or frame
if(KW_CPU_ISA STREQUAL "v7m-fp")
  set(highest 290)
endif()
foreach(frame 1 2 3 5 6 7)
  set(saved saved:0,)
  if(frame EQUAL 7)                                 # guard.c: the overflow is found, the registers may lie below the guard
    set(saved)
  endif()
  qemu_image(kern_guard_${frame} ../kernel/guard.c CONFIG ${guard} DEFINES FRAME_WORDS=${frame})
  qemu_test(kern_guard_${frame} kern_guard_${frame} shift=5,7
            expect=faults:5,overflows:5,resumed:5,${saved}highest:>0,highest:<${highest})
endforeach()
foreach(kind limits limits_guard)
  set(config)
  if(kind STREQUAL "limits_guard")
    set(config CONFIG ${guard})
  endif()
  qemu_image(kern_${kind} ../kernel/limits.c ${config})
  qemu_test(kern_${kind} kern_${kind} shift=5,6 expect=failed_at:0,stacks_ok:65,killed:65,returned:0)
endforeach()
qemu_image(kern_app_guard ../kernel/app.c CONFIG ${guard})
qemu_test(kern_app_guard kern_app_guard shift=5,6,7 expect=started:1,stage:3)
qemu_image(kern_edge ../kernel/edge.c CONFIG ${guard})
qemu_test(kern_edge kern_edge shift=5,6 expect=failed_at:0,survived:+,removed:+)

# ---- the kernel suites of the host as firmware: tests/kernel/test_{kernel,ipc,sched}.c with the harness suite.c. The suites
# are written for the memory of a host, and these machines have 4 MB: budgets.conf of the board leaves them out.
set(kernel_tests 22)
set(ipc_tests 6)
set(sched_tests 11)
foreach(area kernel ipc sched)
  set(pool)
  set(options ${suite})
  if(NOT area STREQUAL "sched")
    set(pool ${KW_ROOT}/tests/harness/kw_test_pool.c)
    list(FILTER options EXCLUDE REGEX "^KW_CFG_LOCK_STATS=")     # without them the locks are in place, as in a product
  endif()
  suite_image(kern_suite_${area} ${KW_ROOT}/tests/kernel/test_${area}.c ${pool}
    CONFIG ${options} KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=1024)
  suite_test(kern_suite_${area} ${${area}_tests})
endforeach()

# ---- start code and single facts
set(plain COMPONENTS ${components} PIN ${KW_PINS_ONE_CORE})
kw_add_image(layout       ${plain} SOURCES ../layout/main.c)
kw_add_image(layout_lto   ${plain} SOURCES ../layout/main.c LTO ON)
foreach(image layout layout_lto)
  qemu_test(${image} ${image} block=no "text=layout ok\\n")
endforeach()
if(MPS2)
  kw_add_image(kern_layout_moved ${plain} SOURCES ../layout/main.c DT_OVERLAYS moved.overlay.dts)
  qemu_test(kern_layout_moved kern_layout_moved block=no entry=reset "text=layout ok\\n")
  qemu_image(kern_app_moved ../kernel/app.c DT_OVERLAYS moved.overlay.dts)
  qemu_test(kern_app_moved kern_app_moved entry=reset expect=started:1,stage:3)
  qemu_image(kern_cpu cpu.c CONFIG KW_CFG_CPU_HZ=25000000)
  qemu_test(kern_cpu kern_cpu shift=5,6 expect=failed_at:0,cycles_per_tick:25000)
endif()

# What the start code makes of the information block of the stage before (../kernel/start.c), and resets by the firmware.
set(plain COMPONENTS ${start} PIN ${KW_PINS_ONE_CORE})
kw_add_image(kern_info ${plain} SOURCES ../kernel/start.c CONFIG KW_CFG_BOOT=1 KW_CFG_BOARD_CLOCK_INIT=0)
qemu_test(kern_info kern_info expect=steps:13,has_info:1,cores:1,ready:0,bits:0,mask:1,online:1)
qemu_test(kern_info_none kern_info block=no expect=steps:13,has_info:0,cores:1,mask:1)
qemu_test(kern_info_crc kern_info block=crc:0 expect=steps:13,has_info:0,cores:1,mask:1)
qemu_test(kern_info_clock kern_info block=flags:0x20,clk_hz:${clock_hz} expect=steps:13,ready:1)
qemu_test(kern_info_clock_wrong kern_info block=flags:0x20,clk_hz:8000000 exit=0xF006 expect=steps:0)
kw_add_image(kern_hook ${plain} SOURCES ../kernel/start.c CONFIG KW_CFG_BOOT=1 KW_CFG_BOARD_CLOCK_INIT=1)
qemu_test(kern_hook kern_hook block=flags:0x20,clk_hz:8000000 expect=steps:123,ready:0)
kw_add_image(kern_warm ${plain} SOURCES ../kernel/warm.c CONFIG KW_CFG_BOOT=1 KW_CFG_BOARD_CLOCK_INIT=0)
qemu_defines(kern_warm NO_INFO_BLOCK)               # nobody writes one again behind a reset
qemu_test(kern_warm kern_warm ram=no expect=count:3,bits:65536,wrong:0)

# The first thread enables a line at once; the memory of a module is quiet when the functions of the loader say so.
qemu_image(kern_first ../kernel/first.c)
qemu_test(kern_first kern_first expect=r_first:0,r_later:0)
qemu_image(kern_pend ../kernel/pend.c CONFIG KW_CFG_DRIVER_MODEL=0)
qemu_test(kern_pend kern_pend expect=failed_at:0,rounds:200)
qemu_image(kern_range ../kernel/range.c CONFIG KW_CFG_MODULES=1)
qemu_test(kern_range kern_range shift=5,7 expect=rounds:24,stopped:24,left_locked:0,late:0,changed:0)

# ---- a complete firmware: the workers work and the samples of the sensor reach the logger
kw_add_image(kern_demo COMPONENTS ${components} fw CONFIG KW_CFG_FW=1 SOURCES ${KW_ROOT}/samples/smp_demo/main.c demo_end.c PIN ${KW_PINS_ONE_CORE}
             DT_OVERLAYS ${bench})
qemu_test(kern_demo kern_demo expect=work_done[0]:+,samples_received:>25,last_sample:>25,kw_fault_count:0)

# ---- library and atomic operations
kw_add_image(kern_lib COMPONENTS ${components} fmt SOURCES lib.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048 KW_CFG_FMT_LL=1)
qemu_test(kern_lib kern_lib expect=failed_at:0,copies:2484,texts:9,numbers:8)
# The guards of storage requests: the arithmetic of 32 bits, the RAM disk, the flash behind callbacks on its model.
kw_add_image(kern_ranges COMPONENTS ${components} guard SOURCES ranges.c ${KW_ROOT}/drivers/block/ramdisk.c
             ${KW_ROOT}/drivers/flash/spinor_cb.c ${KW_ROOT}/tests/models/spi_nor_model.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/tests/models ${KW_ROOT}/arch/sim)
endforeach()
qemu_test(kern_ranges kern_ranges expect=failed_at:0,done:1,spans:>40000,refused:>10000)
# The same for the eMMC subsystem, whose checks are asked directly: this board has no eMMC host.
kw_add_image(kern_ranges_emmc COMPONENTS ${components} guard SOURCES ranges_emmc.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048 KW_CFG_EMMC=1)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_emmc_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/drivers)
endforeach()
qemu_test(kern_ranges_emmc kern_ranges_emmc expect=failed_at:0,done:1,asked:>20000,refused:>10000)
# And for the SPI NOR driver, which the test compiles itself, on a bus that is not there.
kw_add_image(kern_ranges_nor COMPONENTS ${components} guard SOURCES ranges_nor.c ${KW_ROOT}/drivers/flash/spi_nor_parts.c
             PIN ${KW_PINS_ONE_CORE} CONFIG KW_CFG_HANDLER_STACK_SIZE=2048)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_nor_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/drivers)
endforeach()
qemu_test(kern_ranges_nor kern_ranges_nor expect=failed_at:0,done:1,pairs:>3000,refused:>2000)
# And for partitions, driver ramdev and the areas that are closed for writing.
kw_add_image(kern_ranges_part COMPONENTS ${components} storage SOURCES ranges_part.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048 KW_CFG_STORAGE=1 KW_CFG_RAMDISK_BYTES=20480
             DT_OVERLAYS ranges_part.overlay.dts)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_part_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/drivers)
endforeach()
qemu_test(kern_ranges_part kern_ranges_part expect=failed_at:0,done:1,asked:>5000,refused:>4000)
if(MPS2)
  set(atomic KW_CFG_DRIVER_MODEL=0 KW_CFG_MODULES=1)     # with the functions that modules call
  qemu_image(kern_atomic_up atomic.c CONFIG ${atomic})
  kw_add_image(kern_atomic_native COMPONENTS ${components} SOURCES atomic.c bench.c CONFIG ${small} ${atomic}
               PIN KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE DT_OVERLAYS bench.overlay.dts)
  qemu_defines(kern_atomic_native TEST_LINE=KW_DT_TIMER0_IRQ)
  foreach(backend up native)
    qemu_test(kern_atomic_${backend} kern_atomic_${backend} shift=4,5 expect=failed_at:0,lost:0,handled:+)
  endforeach()

  # ---- the driver core with real lines
  kw_add_image(kern_drv COMPONENTS ${components} SOURCES drv.c CONFIG ${small} KW_CFG_CPU_HZ=25000000 PIN ${KW_PINS_ONE_CORE}
               DT_OVERLAYS drv.overlay.dts)
  qemu_test(kern_drv kern_drv shift=5,6 expect=failed_at:0,runs[0]:100,runs[1]:100,others:+)
endif()

# ---- the chip select of a flash, on a bus that is a program: this machine has no SPI controller of a kind that the tree knows
kw_add_image(kern_spi_guard COMPONENTS ${components} SOURCES spi_guard.c CONFIG ${small} KW_CFG_HANDLER_STACK_SIZE=1024
             PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS spi_guard.overlay.dts)
qemu_test(kern_spi_guard kern_spi_guard expect=failed_at:0,done:1,refused:5,tripped:3,guests:20)

# ---- the commands of an eMMC, with a host that is a program
kw_add_image(kern_mmc_guard COMPONENTS ${components} SOURCES mmc_guard.c CONFIG ${small} KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_EMMC=1
             PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS mmc_guard.overlay.dts)
qemu_test(kern_mmc_guard kern_mmc_guard expect=failed_at:0,done:1,jumped:4,refused:61,guests:20)

if(MPS2)
  # ---- the soft stage of the triggers: its line has the priority of the context switch and of the tick
  kw_add_image(kern_trig_soft COMPONENTS ${components} trig SOURCES ../trig/soft.c PIN ${KW_PINS_ONE_CORE}
               CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
               DT_OVERLAYS ../trig/qemu.overlay.dts)
  qemu_test(kern_trig_soft kern_trig_soft expect=failed_at:0,order_frames:100,nested:90,drops:90,lates:30,sets:60,tick_frames:200,ticks_held:+)
endif()

# ---- the console: driver of the UART, with rings and without
# The receive ring holds the whole input: QEMU does not wait between two bytes as a line does.
string(REPEAT "The quick brown fox jumps over the lazy dog. " 8 text)
foreach(rings 0 512)
  kw_add_image(kern_uart_${rings} COMPONENTS ${components} SOURCES uart.c PIN ${KW_PINS_ONE_CORE}
               CONFIG KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_SERIAL_RX_RING=${rings} KW_CFG_SERIAL_TX_RING=${rings})
  qemu_test(kern_uart_${rings} kern_uart_${rings} "input=${text}\\n" expect=failed_at:0,echoed:361
            "text=boot\\nline 00\\nline 01\\n|line 39\\n${text}\\nagain\\n|crash|end\\n")
endforeach()

# A byte that came before the receive interrupt was on.
kw_add_image(kern_uart_early COMPONENTS ${components} SOURCES early.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_SERIAL_RX_RING=0)
qemu_test(kern_uart_early kern_uart_early input=abcdef expect=failed_at:0,got:6)

# ---- applications
set(driver cmsdk_uart)                              # their console is the UART of the machine
if(NOT MPS2)
  set(driver stm32_usart)
endif()
if(EXISTS ${KW_ROOT}/drivers/serial/${driver}.c)
  include(${CMAKE_CURRENT_SOURCE_DIR}/native.cmake)
endif()

# ---- drivers of controllers that these machines do not have: built for this CPU, linted and measured, run by nobody
if(MPS2)
  add_subdirectory(../dma250 dma250)
  add_subdirectory(../dma dma)
endif()

# ---- planted defects: the programs above must find them
if(KW_QEMU_ARM)
  add_test(NAME qemu.planted
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/planted.py ${machine} ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
  set_tests_properties(qemu.planted PROPERTIES LABELS qemu TIMEOUT 1200 SKIP_RETURN_CODE 77 RESOURCE_LOCK kw_qemu)
endif()

# check-qemu: builds the images and runs every test of this directory; check-qemu-quick: one of each kind.
foreach(kind "" -quick)
  set(command ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L "^qemu${kind}$" --no-tests=error --output-on-failure)
  if(NOT KW_QEMU_ARM)
    set(command ${CMAKE_COMMAND} -E echo "No qemu-system-arm: built, not run")
  endif()
  add_custom_target(check-qemu${kind} COMMAND ${command} USES_TERMINAL VERBATIM)
endforeach()
get_property(images GLOBAL PROPERTY KW_QEMU_IMAGES)
add_dependencies(check-qemu ${images})
get_property(images GLOBAL PROPERTY KW_QEMU_QUICK_IMAGES)
add_dependencies(check-qemu-quick ${images})
