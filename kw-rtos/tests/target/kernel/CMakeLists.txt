# The kernel and the start code as machine code on scripts/kwemu. stub.S stands for whatever runs before a firmware: it
# parks the other cores, writes the information block and enters the image. Runners: tests/emu/kernel/.
#
# Every test runs on the board that describes its machine: emu_m0 has everything that needs several cores, a board with
# one core the kernel on that one, a board with the stack guard the guard and the start through VTOR.
set(stub ${CMAKE_CURRENT_BINARY_DIR}/stub.elf)
add_custom_command(OUTPUT ${stub}
  COMMAND ${CMAKE_C_COMPILER} -mcpu=cortex-m0 -mthumb -nostdlib -Wl,-Ttext=0,--entry=0,--fatal-warnings
          -o ${stub} ${CMAKE_CURRENT_SOURCE_DIR}/stub.S
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/stub.S
  COMMENT "Stub that starts the test firmware" VERBATIM)
add_custom_target(kern_stub ALL DEPENDS ${stub})
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS kern_stub)

set(components kernel work arch arch_kernel arch_common soc libc crc)
# A tick every 6000 cycles; threads of one priority change at every tick. With 3000 the tick handler and the switch that
# it asks for leave no time for threads, when four cores contend for the kernel lock ('cycles' schedule).
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=512 KW_CFG_TIME_SLICE_TICKS=1)

# kern_image(<name> <source> <number of cores> [<argument of kw_add_image>...]): the overlay gives the board the cores
function(kern_image name source cores)
  cmake_parse_arguments(A "" "" "CONFIG;DT_OVERLAYS" ${ARGN})
  if(cores GREATER 2)
    list(APPEND A_DT_OVERLAYS cpus${cores}.overlay.dts)
  endif()
  set(more)
  if(A_DT_OVERLAYS)
    list(APPEND more DT_OVERLAYS ${A_DT_OVERLAYS})
  endif()
  if(cores GREATER 1)
    list(APPEND more PIN KW_CFG_NUM_CORES=${cores})
  else()
    list(APPEND more PIN ${KW_PINS_ONE_CORE})
  endif()
  kw_add_image(${name} COMPONENTS ${components} SOURCES ${source} CONFIG ${small} ${A_CONFIG} ${more})
endfunction()

# kern_test(<name> <runner> <image> [<argument>...])
function(kern_test name runner image)
  add_test(NAME emu.${name}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/${runner} ${stub} $<TARGET_FILE:${image}.elf> ${ARGN})
  set_tests_properties(emu.${name} PROPERTIES LABELS emu TIMEOUT 600)
endfunction()

# kern_defines(<image> <macro>[=<value>]...): for every source of the image
function(kern_defines image)
  get_property(targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE ${ARGN})
  endforeach()
endfunction()

# ---- the kernel on one core; other cores of the chip stay in the stub
kern_image(kern_app_1 app.c 1)
kern_test(kern_app_1 run_kernel.py kern_app_1)

if(KW_BOARD STREQUAL "emu_m0p")
  # Cortex-M0+: VTOR, MPU.
  foreach(cores 1 2)
    foreach(frame 1 2 3 5)
      kern_image(kern_guard_${cores}_${frame} guard.c ${cores})
      kern_defines(kern_guard_${cores}_${frame} FRAME_WORDS=${frame})
      kern_test(kern_guard_${cores}_${frame} run_guard.py kern_guard_${cores}_${frame})
    endforeach()
  endforeach()
  # The complete kernel with a guard that moves at every switch; the cores wait in the stub or in the image itself.
  kern_image(kern_app_2 app.c 2)
  foreach(scenario plain direct)
    kern_test(kern_app_2_${scenario} run_kernel.py kern_app_2 --scenario ${scenario})
  endforeach()
  # The second core belongs to no image: it stays in the kw_arch_park of this one.
  kern_test(kern_app_1_direct run_kernel.py kern_app_1 --scenario direct)
endif()
if(NOT KW_BOARD STREQUAL "emu_m0")
  return()
endif()

# ---- the whole kernel on 2 to 4 cores, with both locks; what core 0 may find when it starts the others
foreach(cores 2 3 4)
  foreach(backend SWLOCK SYNCLOCK)
    set(app kern_app_${cores}_${backend})
    kern_image(${app} app.c ${cores} CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
    foreach(schedule lockstep cycles random)
      kern_test(${app}_${schedule} run_kernel.py ${app} --schedule ${schedule})
    endforeach()
  endforeach()
  foreach(scenario stale_go stale_stop late absent)
    kern_test(kern_start_${cores}_${scenario} run_kernel.py kern_app_${cores}_SWLOCK --scenario ${scenario})
  endforeach()
  kern_image(kern_sat_${cores} sat.c ${cores} CONFIG KW_CFG_ARM_SYSTICK=0)
  foreach(schedule lockstep cycles)
    kern_test(kern_sat_${cores}_${schedule} run_sat.py kern_sat_${cores} --schedule ${schedule} --pauses 8)
  endforeach()
  # The compiled lock against the model: its words lie in a region of their own, which the test watches.
  kern_image(kern_conf_${cores} sat.c ${cores} CONFIG KW_CFG_ARM_SYSTICK=0 DT_OVERLAYS shared.overlay.dts)
  kern_test(kern_conform_${cores} test_conform.py kern_conf_${cores})
endforeach()
# More cores than the image is built for: they stay in the stub. Fewer than the devicetree has: the image goes on without.
kern_image(kern_surplus app.c 2 DT_OVERLAYS cpus4.overlay.dts)
kern_test(kern_surplus run_kernel.py kern_surplus)
kern_test(kern_app_1_alone run_kernel.py kern_app_1 --cores 1)

# ---- start: information block, boot context, the first thread, cores that are missing
kern_image(kern_boot boot.c 2)
kern_test(kern_boot run_checks.py kern_boot steps=5000000
          expect=info_ok:1,cores:2,r_before:0,r_after:0,r_call:-3,r_thread:0,online:0)
# The first thread enables a line at once, whichever core runs it; the self-test makes the start long.
kern_image(kern_first first.c 3 CONFIG KW_CFG_ATOMIC_SELFTEST=1)
kern_test(kern_first run_checks.py kern_first expect=r_first:0,r_later:0)
kern_test(kern_first_absent run_checks.py kern_first schedule=cycles absent=2 expect=r_first:0,r_later:0)
kern_image(kern_first_irq2 first.c 3 CONFIG KW_CFG_IRQ_CORE=2)
kern_test(kern_first_irq2 run_checks.py kern_first_irq2 expect=r_first:0,r_later:0)
kern_test(kern_first_irq2_slow run_checks.py kern_first_irq2 slow=2 expect=r_first:0,r_later:0)
# The core that takes the ticks or the device interrupts is missing: kw_fatal_hook(5), not a kernel without time.
kern_image(kern_tick1 app.c 3 CONFIG KW_CFG_TICK_CORE=1)
kern_test(kern_tick1 run_kernel.py kern_tick1)
kern_test(kern_tick1_absent run_checks.py kern_tick1 absent=1 exit=0xF005 steps=30000000)
kern_test(kern_irq2_absent run_checks.py kern_first_irq2 absent=2 exit=0xF005 steps=30000000)

# ---- a complete firmware: both cores work, the samples of the sensor reach the logger (one every million cycles)
kern_test(smp_demo run_checks.py smp_demo exit=any steps=8000000
          expect=work_done[0]:+,work_done[1]:+,samples_received:+,last_sample:+,kw_fault_count:0)

# ---- interrupts between cores
# No handler of a line after kw_arch_irq_disable() + kw_arch_irq_sync() from another core: with the driver core, and
# with a handler of the program, which sees more.
kern_image(kern_sync sync.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_image(kern_sync_own sync.c 2 CONFIG KW_CFG_ARM_SYSTICK=0 KW_CFG_DRIVER_MODEL=0)
kern_test(kern_sync run_checks.py kern_sync line=600 expect=v_late:0,rounds:3000,served:+)
foreach(gap 300 350 400 600)                             # 300: the interrupt core does little else
  kern_test(kern_sync_own_${gap} run_checks.py kern_sync_own seed=${gap} line=${gap}
            expect=v_start:0,v_end:0,v_late:0,v_alone:0,rounds:3000,served:+)
endforeach()
# A blocking call while the inter-processor interrupt of another core is still on its way.
foreach(backend SWLOCK SYNCLOCK)
  kern_image(kern_ipi_${backend} ipi.c 2 CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
  foreach(late 0 300 1000)
    kern_test(kern_ipi_${backend}_${late} run_checks.py kern_ipi_${backend} ipi=${late} expect=rounds:3000,woken:+)
  endforeach()
endforeach()
kern_test(kern_app_2_ipi300 run_checks.py kern_app_2_SWLOCK ipi=300 line=700)
kern_test(kern_app_4_ipi600 run_checks.py kern_app_4_SWLOCK ipi=600 line=700)

# ---- kw_atomic_set() against kw_atomic_add() of the other core, and the control that shows what a plain store does
kern_image(kern_setrace setrace.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_test(kern_setrace run_checks.py kern_setrace expect=sets:2000,lost:0 steps=20000000)
kern_image(kern_setrace_control setrace.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_defines(kern_setrace_control PLAIN_SET)
kern_test(kern_setrace_control run_checks.py kern_setrace_control expect=sets:2000,lost:+ steps=20000000)

# ---- the self-test, and the control: a lock cell that lets everybody in
kern_image(kern_selftest first.c 2 CONFIG KW_CFG_ATOMIC_SELFTEST=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SYNCLOCK)
kern_test(kern_selftest run_checks.py kern_selftest expect=r_first:0)
kern_test(kern_selftest_control run_checks.py kern_selftest cell=open exit=0xF005)
