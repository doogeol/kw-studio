# Triggers (kw/kw_trig.h) as machine code: on one core, and on the boards with several on two. The stub in front of the image
# and the runner are those of ../kernel.
get_property(stub GLOBAL PROPERTY KW_EMU_STUB)

# trig_image(<name> <source> <number of cores> [<option>=<value>...])
function(trig_image name source cores)
  if(cores EQUAL 1)                                  # an image for one core without a device has no lines: the overlay gives some
    set(more PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS ${KW_ROOT}/tests/target/kernel/lines.overlay.dts)
  else()
    set(more PIN KW_CFG_NUM_CORES=${cores})
  endif()
  kw_add_image(${name} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc SOURCES ${source}
    CONFIG KW_CFG_TRIG=1 KW_CFG_DRIVER_MODEL=0 KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=512 ${ARGN} ${more})
endfunction()

set(cores 1)
if(KW_BOARD MATCHES "^emu_m[03]$")
  list(APPEND cores 2)
endif()
foreach(n ${cores})
  trig_image(trig_list_${n} main.c ${n})
  add_test(NAME emu.trig_list_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_list_${n}.elf>
            expect=failed_at:0,frames:200,steps:600,sem_runs:200,bits_runs:200,work_runs:200,reports:0)
  set_tests_properties(emu.trig_list_${n} PROPERTIES LABELS emu TIMEOUT 600)
  if(n EQUAL 1)
    trig_image(trig_jobs_1 jobs.c 1)
  else()
    trig_image(trig_jobs_${n} jobs.c ${n} KW_CFG_TRIG_HORIZON=65535)       # the largest value has to compile, too
  endif()
  add_test(NAME emu.trig_jobs_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_jobs_${n}.elf>
            expect=failed_at:0,frames:300,first_runs:300,each_runs:300,third_runs:100,once_runs:150,sem_runs:150,late:300,removed:300,reports:0)
  set_tests_properties(emu.trig_jobs_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()

# ---- the soft stage, through the driver core
# soft_image(<name> <source> <number of cores> [<overlay>...] [CONFIG <option>=<value>...])
function(soft_image name source cores)
  cmake_parse_arguments(PARSE_ARGV 3 A "" "" "CONFIG")
  if(cores EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=${cores})
  endif()
  kw_add_image(${name} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc crc SOURCES ${source}
    CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024 ${A_CONFIG}
    PIN ${pin} DT_OVERLAYS ${A_UNPARSED_ARGUMENTS})
endfunction()

set(least)
if(KW_BOARD STREQUAL "emu_m3_s")            # three bits of priority, and nobody uses the inter-processor interrupt
  set(least least.overlay.dts)
endif()
set(expect failed_at:0,order_frames:100,sem_runs:100,nested:90,drops:90,lates:30,sets:60,overruns:90,wait_runs:100)
if(KW_BOARD MATCHES "^emu_m3")              # with a cycle counter
  string(APPEND expect ,tick_frames:200,ticks_held:+)
endif()
set(gaps 3000 4000 7000)                    # steps of all cores of the chip; below, two slow cores rarely start one entry of a frame in time
if(KW_BOARD MATCHES "_s$")                  # a chip with one core
  set(gaps 1200 1800 2500)
endif()
foreach(n ${cores})
  soft_image(trig_soft_${n} soft.c ${n} trig.overlay.dts ${least})
  add_test(NAME emu.trig_soft_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_soft_${n}.elf> expect=${expect})
  soft_image(trig_soft_any_${n} soft_any.c ${n} trig.overlay.dts ${least})
  foreach(gap ${gaps})
    add_test(NAME emu.trig_soft_any_${n}_${gap}
      COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/run_checks.py ${stub} $<TARGET_FILE:trig_soft_any_${n}.elf>
              schedule=random line=${gap} expect=failed_at:0,frames:1500,overruns:+,runs:+,late_runs:+,drops:+,sets:+,partly:+)
    set_tests_properties(emu.trig_soft_any_${n}_${gap} PROPERTIES LABELS emu TIMEOUT 600)
  endforeach()
  set_tests_properties(emu.trig_soft_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()

# ---- time
# On the chips with one core: the lock is nothing but masked interrupts there, and what is measured is the trigger. The
# paths of ../paths have it on several cores. Neither image has the checks and counters that change the code.
if(KW_BOARD MATCHES "^emu_.*_s$")
  soft_image(trig_cost cost.c 1 trig.overlay.dts ${least} CONFIG KW_CFG_ARM_SYSTICK=0)
  soft_image(trig_rate rate.c 1 trig.overlay.dts ${least} CONFIG KW_CFG_TRIG_STATS=1)
  set(run ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_trig.py)
  add_test(NAME emu.trig_cost COMMAND ${run} cost ${stub} $<TARGET_FILE:trig_cost.elf>)
  add_test(NAME emu.trig_rate COMMAND ${run} rate ${stub} $<TARGET_FILE:trig_rate.elf>)
  add_test(NAME emu.trig_rate_jitter COMMAND ${run} rate ${stub} $<TARGET_FILE:trig_rate.elf> --jitter 3000 --seed 2)
  set_tests_properties(emu.trig_cost emu.trig_rate emu.trig_rate_jitter PROPERTIES LABELS emu TIMEOUT 600)
endif()

# ---- a frame at any instruction between two soft entries: needs a cycle counter for the deadline
if(KW_BOARD MATCHES "^emu_m3.*_s$")
  soft_image(trig_torn torn.c 1 trig.overlay.dts ${least})
  add_test(NAME emu.trig_torn COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_torn.py ${stub} $<TARGET_FILE:trig_torn.elf>)
  set_tests_properties(emu.trig_torn PROPERTIES LABELS emu TIMEOUT 600)
endif()

# ---- modules
# A component, because the export step has to find the header.
kw_component(trigmod_app SOURCES trigmod.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
foreach(n ${cores})
  if(n EQUAL 1)
    set(pin ${KW_PINS_ONE_CORE})
  else()
    set(pin KW_CFG_NUM_CORES=${n})
  endif()
  kw_add_image(trigmod_${n} COMPONENTS kernel work trig arch arch_kernel arch_common soc boot libc libgcc crc module trigmod_app
    CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_MODULES=1 KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
    PIN ${pin} DT_OVERLAYS trig.overlay.dts ${least} EXPORTS ALL)
endforeach()
# The module files are built once, for the firmware with one core, and loaded by both.
foreach(name scene left)
  kw_add_module(trigmod_${name} FIRMWARE trigmod_1 SOURCES mod_${name}.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR})
  set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS trigmod_${name})
endforeach()
foreach(n ${cores})
  add_test(NAME emu.trigmod_${n}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/run_trigmod.py ${stub} $<TARGET_FILE:trigmod_${n}.elf> ${CMAKE_CURRENT_BINARY_DIR})
  set_tests_properties(emu.trigmod_${n} PROPERTIES LABELS emu TIMEOUT 600)
endforeach()
