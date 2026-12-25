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
