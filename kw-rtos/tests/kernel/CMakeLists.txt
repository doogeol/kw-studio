# KW_TEST_POOL: for the areas that include kw_test_pool.h.
kw_add_host_test(kernel SOURCES test_kernel.c ${KW_TEST_POOL})
kw_add_host_test(ipc SOURCES test_ipc.c ${KW_TEST_POOL})
kw_add_host_test(sched SOURCES test_sched.c)
# The defects of the wait and wake paths, the start order: one test each.
kw_add_host_test(regress SOURCES test_regress.c)
# What a wait leaves behind that ends without success: priorities, readers behind a writer, results.
kw_add_host_test(waits SOURCES test_waits.c)

# The same on one core without lock statistics: only then do kernel and tests have the spinlock, the interrupt lock and
# kw_thread_self() in place (KW_LOCKS_IN_PLACE in kw/kw.h). test_sched.c counts locks and needs the statistics.
foreach(area kernel ipc regress arch)
  set(pool)
  if(area MATCHES "^(kernel|ipc)$")
    set(pool ${KW_TEST_POOL})
  endif()
  set(variants c01-up)
  if(area STREQUAL "kernel")
    list(APPEND variants c01t)
  endif()
  kw_add_host_test(${area}_in_place SOURCES test_${area}.c ${pool} VARIANTS ${variants} COMPONENTS ${KW_TEST_COMPONENTS}
    WITHOUT KW_CFG_LOCK_STATS CONFIG KW_CFG_DRIVER_MODULES=1)
endforeach()

# What the module loader uses to clean up the memory of a module; and the same with the checks of the lock discipline.
kw_add_host_test(range SOURCES test_range.c)
kw_add_host_test(range_debug SOURCES test_range.c VARIANTS c01-up c04-swlock
  COMPONENTS kernel work arch arch_kernel arch_common soc CONFIG KW_CFG_LOCK_DEBUG=1)

# The software lock as a model, every state of it: 2 to 4 cores against tests/emu/kwlockmc.expect.
add_test(NAME arch.lockmc COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kwlockmc.py)
set_tests_properties(arch.lockmc PROPERTIES LABELS area-arch TIMEOUT 900)
# The same for the mutex: its short ways and other forms of it, with tests/emu/kwmutexmc.expect.
add_test(NAME arch.mutexmc COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kwmutexmc.py)
set_tests_properties(arch.mutexmc PROPERTIES LABELS area-arch TIMEOUT 900)

# The architecture layer: atomic operations, lock words, masking, interrupt lines. The kernel side of it is also what every
# other area runs on in the backend variants.
kw_add_host_test(arch SOURCES test_arch.c)
set(port kernel work arch arch_kernel arch_common soc)
# The same with the choices that no variant has: device lines on another core and without the driver core, the lock of the
# word flags without the turn word, a kernel lock without tickets; and with the checks of the lock discipline.
kw_add_host_test(arch_choices SOURCES test_arch.c VARIANTS c04-swlock COMPONENTS ${port}
  CONFIG KW_CFG_IRQ_CORE=2 KW_CFG_DRIVER_MODEL=0 KW_CFG_SWLOCK_VARIANT=KW_SWLOCK_ASYM KW_CFG_KLOCK_FAIR=0)
kw_add_host_test(arch_debug SOURCES test_arch.c VARIANTS c01-up c04-swlock COMPONENTS ${port} CONFIG KW_CFG_LOCK_DEBUG=1)

# The lock layer without a kernel, every core in it all the time.
kw_add_host_test(guard SOURCES test_guard.c NO_HARNESS COMPONENTS ${port}
  VARIANTS c01 c02 c04 c16 c01-up c02-swlock c03-swlock c04-swlock c16-swlock c02-synclock c04-synclock)
kw_add_host_test(guard_asym SOURCES test_guard.c NO_HARNESS VARIANTS c04-swlock COMPONENTS ${port}
  CONFIG KW_CFG_SWLOCK_VARIANT=KW_SWLOCK_ASYM)
kw_add_host_test(guard_bytes SOURCES test_guard.c NO_HARNESS VARIANTS c03-swlock c04-swlock COMPONENTS ${port}
  CONFIG KW_CFG_SWLOCK_WORD_FLAGS=0)
kw_add_host_test(guard_id_cell SOURCES test_guard.c NO_HARNESS VARIANTS c02-synclock c04-synclock COMPONENTS ${port}
  CONFIG KW_CFG_SIM_SYNCLOCK_STYLE=2)

# Negative controls: without the barriers the software lock lets two cores in, without the interrupt token handlers run
# inside masked sections. If one of them passes, the simulation has stopped to show that kind of defect.
kw_add_host_test(guard_no_barrier_control SOURCES test_guard.c NO_HARNESS EXPECT FAIL VARIANTS c04-swlock COMPONENTS ${port}
  DEFINES KW_SIM_NO_BARRIER)
kw_add_host_test(arch_no_token_control SOURCES test_arch.c EXPECT FAIL VARIANTS c02 COMPONENTS ${port}
  DEFINES KW_SIM_NO_TOKEN)

# The heap: several regions, sizes, alignment, bad pointers, the system heap over pieces of a made-up chip; with both engines,
# every number of cores and every lock. The same for the older tests that use a heap: they run with TLSF, too.
set(heap_variants c01 c02 c04 c16 c04t c01-up c02-swlock c04-swlock c02-synclock c04-synclock)
set(heap_config KW_CFG_SYS_HEAP=1 KW_CFG_MEM_STATS=1)
kw_add_host_test(heap SOURCES test_heap.c ${KW_TEST_POOL} VARIANTS ${heap_variants} COMPONENTS ${port} CONFIG ${heap_config})
kw_add_host_test(heap_tlsf SOURCES test_heap.c ${KW_TEST_POOL} VARIANTS ${heap_variants} COMPONENTS ${port}
  CONFIG ${heap_config} KW_CFG_HEAP_TLSF=1)
# Memory that comes in the few instructions in which a thread goes to sleep for it. Two cores are busy, a third one runs the test.
kw_add_host_test(heap_window SOURCES test_heap_window.c ${KW_TEST_POOL} VARIANTS c04 c04-swlock c04-synclock COMPONENTS ${port})
kw_add_host_test(heap_cut SOURCES test_heap_cut.c VARIANTS c01 COMPONENTS ${port}
  CONFIG KW_CFG_HEAP_TLSF=1 KW_CFG_HEAP_TLSF_MAX_LOG2=12)
kw_add_host_test(ipc_tlsf SOURCES test_ipc.c ${KW_TEST_POOL} VARIANTS ${heap_variants} COMPONENTS ${port}
  CONFIG KW_CFG_HEAP_TLSF=1)
foreach(area sched regress)
  kw_add_host_test(${area}_tlsf SOURCES test_${area}.c VARIANTS c01 c02 c04 c04-swlock c04-synclock COMPONENTS ${port}
    CONFIG KW_CFG_HEAP_TLSF=1)
endforeach()
# Both engines in one program, without the option: millions of operations against a model.
set_source_files_properties(heap_engine_tlsf.c PROPERTIES COMPILE_OPTIONS -I${KW_ROOT}/third_party/tlsf/libc)
kw_add_host_test(heap_engines SOURCES test_heap_engines.c heap_engine_list.c heap_engine_tlsf.c VARIANTS c01 COMPONENTS ${port})
# Every block of both engines against a second description of them: all short sequences, and random sets of regions.
kw_add_host_test(heap_model SOURCES test_heap_model.c heap_engine_list.c heap_engine_tlsf.c VARIANTS c01 COMPONENTS ${port})

# Triggers. The second build is the one that a product has: without the counters, and on one core with the locks in place.
kw_add_host_test(trig SOURCES test_trig.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock COMPONENTS ${port} trig
  CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_in_place SOURCES test_trig.c VARIANTS c01-up COMPONENTS ${port} trig WITHOUT KW_CFG_LOCK_STATS
  CONFIG KW_CFG_TRIG=1)
# Their jobs: one property after the other, and random calls against a model. Both count the jobs that a call walks past.
kw_add_host_test(trig_jobs SOURCES test_trig_jobs.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock COMPONENTS ${port} trig
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_jobs_in_place SOURCES test_trig_jobs.c VARIANTS c01-up COMPONENTS ${port} trig
  WITHOUT KW_CFG_LOCK_STATS DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1)
kw_add_host_test(trig_model SOURCES test_trig_model.c VARIANTS c01 c04-swlock COMPONENTS ${port} trig
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_txn SOURCES test_trig_txn.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock COMPONENTS ${port} trig
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_txn_in_place SOURCES test_trig_txn.c VARIANTS c01-up COMPONENTS ${port} trig
  WITHOUT KW_CFG_LOCK_STATS DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1)
# The soft stage, its reports, and the threads that wait, on lines of the simulated interrupt controller and through the driver
# core: with the counters, then without them and on one core with the locks in place, and without a soft stage, where only the
# waits are left. The bundles and the model once more with SOFT work.
set(here ${CMAKE_CURRENT_SOURCE_DIR})
set(soft COMPONENTS ${port} trig DTS full DT_OVERLAYS ${here}/trig_soft.overlay.dts)
set(lines ${soft} ${here}/trig_source.overlay.dts)
kw_add_host_test(trig_soft SOURCES test_trig_soft.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock ${lines}
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_soft_in_place SOURCES test_trig_soft.c VARIANTS c01-up ${lines} WITHOUT KW_CFG_LOCK_STATS
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1)
kw_add_host_test(trig_soft_debug SOURCES test_trig_soft.c VARIANTS c04-swlock ${lines}
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_LOCK_DEBUG=1)     # with the checks of the lock discipline
kw_add_host_test(trig_no_soft SOURCES test_trig_soft.c VARIANTS c01 c04 ${lines} CONFIG KW_CFG_TRIG=1)
kw_add_host_test(trig_soft_txn SOURCES test_trig_txn.c VARIANTS c01 c04 c04-swlock ${soft}
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
# What is given back to the caller, and when. The second build has several cores without modules: the lock that an owner of a job
# is held with has to be there for kw_trig_destroy() alone.
kw_add_host_test(trig_life SOURCES test_trig_life.c VARIANTS c01 c04 ${lines}
  DEFINES KW_TRIG_COUNT_WALK KW_TRIG_SEAM_OWNER KW_TRIG_SEAM_FREE CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_life_nomod SOURCES test_trig_life.c VARIANTS c04 ${lines} WITHOUT KW_CFG_MODULES
  DEFINES KW_TRIG_COUNT_WALK KW_TRIG_SEAM_OWNER KW_TRIG_SEAM_FREE CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_soft_model SOURCES test_trig_model.c VARIANTS c01 c04-swlock ${soft}
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
