# KW_TEST_POOL: for the areas that include kw_test_pool.h.
# KW_TEST_POOL은 kw_test_pool.h를 포함하는 영역에 사용한다.
kw_add_host_test(kernel SOURCES test_kernel.c ${KW_TEST_POOL})
kw_add_host_test(ipc SOURCES test_ipc.c ${KW_TEST_POOL})
kw_add_host_test(sched SOURCES test_sched.c)
kw_add_host_test(placement SOURCES test_placement.c COMPONENTS kernel work arch arch_kernel arch_common soc
  WITHOUT KW_CFG_SMP_AUTO_MIGRATE KW_CFG_TIME_SLICE_TICKS)
kw_add_host_test(placement_slow SOURCES test_placement.c VARIANTS c01 c04
  COMPONENTS kernel work arch arch_kernel arch_common soc
  WITHOUT KW_CFG_SMP_AUTO_MIGRATE KW_CFG_TIME_SLICE_TICKS KW_CFG_TICK_HZ CONFIG KW_CFG_TICK_HZ=250)
# The defects of the wait and wake paths, the start order: one test each.
# 대기와 깨우기 경로의 결함, 시작 순서를 각각 별도로 시험한다.
kw_add_host_test(regress SOURCES test_regress.c)
# What a wait leaves behind that ends without success: priorities, readers behind a writer, results.
# 대기가 실패한 뒤 남는 우선순위, 쓰기 대기자 뒤의 읽기 대기자, 결과를 확인한다.
kw_add_host_test(waits SOURCES test_waits.c)

# The same on one core without lock statistics: only then do kernel and tests have the spinlock, the interrupt lock and
# kw_thread_self() in place (KW_LOCKS_IN_PLACE in kw/kw.h). test_sched.c counts locks and needs the statistics.
# 같은 테스트를 잠금 통계 없이 단일 코어로 실행한다. 이때만 커널과 테스트에서 스핀락, 인터럽트 잠금, kw_thread_self()를 인라인으로
# 쓴다(kw/kw.h의 KW_LOCKS_IN_PLACE). test_sched.c는 잠금 횟수를 세므로 통계가 필요하다.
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
# 모듈 로더가 모듈 메모리를 정리할 때 쓰는 기능을 시험한다. 잠금 규칙 검사도 켜고 반복한다.
kw_add_host_test(range SOURCES test_range.c)
kw_add_host_test(range_debug SOURCES test_range.c VARIANTS c01-up c04-swlock
  COMPONENTS kernel work arch arch_kernel arch_common soc CONFIG KW_CFG_LOCK_DEBUG=1)

# The software lock as a model, every state of it: 2 to 4 cores against tests/emu/kwlockmc.expect.
# 소프트웨어 잠금 모델의 모든 상태를 코어 2개부터 4개까지 tests/emu/kwlockmc.expect와 비교한다.
add_test(NAME arch.lockmc COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kwlockmc.py)
set_tests_properties(arch.lockmc PROPERTIES LABELS area-arch TIMEOUT 900)
# The same for the mutex: its short ways and other forms of it, with tests/emu/kwmutexmc.expect.
# mutex의 빠른 경로와 다른 구현들도 마찬가지로 tests/emu/kwmutexmc.expect와 비교한다.
add_test(NAME arch.mutexmc COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kwmutexmc.py)
set_tests_properties(arch.mutexmc PROPERTIES LABELS area-arch TIMEOUT 900)

# The architecture layer: atomic operations, lock words, masking, interrupt lines. The kernel side of it is also what every
# other area runs on in the backend variants.
# 아키텍처 계층의 원자 연산, 잠금 워드, 마스킹, 인터럽트 라인을 검사한다. 백엔드별 구성에서 다른 모든 영역도 이 계층의 커널 부분
# 위에서 동작한다.
kw_add_host_test(arch SOURCES test_arch.c)
set(port kernel work arch arch_kernel arch_common soc)
# The same with the choices that no variant has: device lines on another core and without the driver core, the lock of the
# word flags without the turn word, a kernel lock without tickets; and with the checks of the lock discipline.
# 기존 구성에 없는 선택지도 같은 방식으로 검사한다. 다른 코어의 장치 라인, 드라이버 코어가 없는 경우, 순번 워드 없는 워드 플래그
# 잠금, 티켓 없는 커널 잠금을 다룬다. 잠금 규칙 검사도 켜서 반복한다.
kw_add_host_test(arch_choices SOURCES test_arch.c VARIANTS c04-swlock COMPONENTS ${port}
  CONFIG KW_CFG_IRQ_CORE=2 KW_CFG_DRIVER_MODEL=0 KW_CFG_SWLOCK_VARIANT=KW_SWLOCK_ASYM KW_CFG_KLOCK_FAIR=0)
kw_add_host_test(arch_debug SOURCES test_arch.c VARIANTS c01-up c04-swlock COMPONENTS ${port} CONFIG KW_CFG_LOCK_DEBUG=1)

# The lock layer without a kernel, every core in it all the time.
# 커널 없이 모든 코어가 잠금 계층만 계속 실행한다.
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
# 음성 대조군이다. 배리어가 없으면 두 코어가 소프트웨어 잠금에 동시에 진입하고 인터럽트 토큰이 없으면 마스킹 구간에서 핸들러가
# 실행된다. 하나라도 통과하면 시뮬레이션이 해당 결함을 더 이상 드러내지 못하는 것이다.
kw_add_host_test(guard_no_barrier_control SOURCES test_guard.c NO_HARNESS EXPECT FAIL VARIANTS c04-swlock COMPONENTS ${port}
  DEFINES KW_SIM_NO_BARRIER)
kw_add_host_test(arch_no_token_control SOURCES test_arch.c EXPECT FAIL VARIANTS c02 COMPONENTS ${port}
  DEFINES KW_SIM_NO_TOKEN)

# The heap: several regions, sizes, alignment, bad pointers, the system heap over pieces of a made-up chip; with both engines,
# every number of cores and every lock. The same for the older tests that use a heap: they run with TLSF, too.
# 두 힙 구현과 모든 코어 수 및 잠금 조합에서 여러 영역, 크기, 정렬, 잘못된 포인터, 가상 칩의 여러 영역에 걸친 시스템 힙을
# 시험한다. 힙을 쓰는 기존 테스트도 TLSF로 실행한다.
set(heap_variants c01 c02 c04 c16 c04t c01-up c02-swlock c04-swlock c02-synclock c04-synclock)
set(heap_config KW_CFG_SYS_HEAP=1 KW_CFG_MEM_STATS=1)
kw_add_host_test(heap SOURCES test_heap.c ${KW_TEST_POOL} VARIANTS ${heap_variants} COMPONENTS ${port} CONFIG ${heap_config})
kw_add_host_test(heap_tlsf SOURCES test_heap.c ${KW_TEST_POOL} VARIANTS ${heap_variants} COMPONENTS ${port}
  CONFIG ${heap_config} KW_CFG_HEAP_TLSF=1)
# Memory that comes in the few instructions in which a thread goes to sleep for it. Two cores are busy, a third one runs the test.
# 스레드가 메모리를 기다리며 잠드는 몇 개의 명령 사이에 메모리가 생기는 경우다. 코어 두 개가 작업하고 세 번째 코어가 테스트를
# 실행한다.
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
# 옵션에 관계없이 두 구현을 한 프로그램에 넣어 수백만 번의 연산을 모델과 비교한다.
set_source_files_properties(heap_engine_tlsf.c PROPERTIES COMPILE_OPTIONS -I${KW_ROOT}/third_party/tlsf/libc)
kw_add_host_test(heap_engines SOURCES test_heap_engines.c heap_engine_list.c heap_engine_tlsf.c VARIANTS c01 COMPONENTS ${port})
# Every block of both engines against a second description of them: all short sequences, and random sets of regions.
# 각 구현의 모든 블록을 독립적인 설명과 대조한다. 짧은 순서를 모두 시험하고 영역 구성도 무작위로 만든다.
kw_add_host_test(heap_model SOURCES test_heap_model.c heap_engine_list.c heap_engine_tlsf.c VARIANTS c01 COMPONENTS ${port})

# Triggers. The second build is the one that a product has: without the counters, and on one core with the locks in place.
# 트리거 테스트의 두 번째 빌드는 제품 구성처럼 카운터를 빼고 코어 하나에서 잠금을 인라인으로 쓴다.
kw_add_host_test(trig SOURCES test_trig.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock COMPONENTS ${port} trig
  CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_in_place SOURCES test_trig.c VARIANTS c01-up COMPONENTS ${port} trig WITHOUT KW_CFG_LOCK_STATS
  CONFIG KW_CFG_TRIG=1)
# Their jobs: one property after the other, and random calls against a model. Both count the jobs that a call walks past.
# 트리거 작업의 속성을 하나씩 확인하고 무작위 호출을 모델과 비교한다. 두 테스트 모두 호출이 지나가는 작업 수를 센다.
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
# 모의 인터럽트 컨트롤러의 라인과 드라이버 코어를 통해 소프트 단계, 보고 내용, 대기 스레드를 시험한다. 먼저 카운터를 켜고, 이어서
# 카운터 없이 코어 하나에서 잠금을 인라인으로 쓴다. 소프트 단계 없이 대기만 남긴 구성도 시험한다. 묶음 및 모델 테스트는 SOFT
# 작업을 넣어 반복한다.
set(here ${CMAKE_CURRENT_SOURCE_DIR})
set(soft COMPONENTS ${port} trig DTS full DT_OVERLAYS ${here}/trig_soft.overlay.dts)
set(lines ${soft} ${here}/trig_source.overlay.dts)
kw_add_host_test(trig_soft SOURCES test_trig_soft.c VARIANTS c01 c02 c04 c04t c04-swlock c04-synclock ${lines}
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_soft_in_place SOURCES test_trig_soft.c VARIANTS c01-up ${lines} WITHOUT KW_CFG_LOCK_STATS
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1)
kw_add_host_test(trig_soft_debug SOURCES test_trig_soft.c VARIANTS c04-swlock ${lines}
  DEFINES KW_TRIG_SEAM CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_LOCK_DEBUG=1)     # with the checks of the lock discipline
      # 잠금 규칙 검사를 켠다
kw_add_host_test(trig_no_soft SOURCES test_trig_soft.c VARIANTS c01 c04 ${lines} CONFIG KW_CFG_TRIG=1)
kw_add_host_test(trig_soft_txn SOURCES test_trig_txn.c VARIANTS c01 c04 c04-swlock ${soft}
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
# What is given back to the caller, and when. The second build has several cores without modules: the lock that an owner of a job
# is held with has to be there for kw_trig_destroy() alone.
# 호출자에게 무엇을 언제 돌려주는지 확인한다. 두 번째 빌드는 모듈 없이 코어가 여러 개다. kw_trig_destroy() 하나만을 위해서라도
# 작업 소유자를 붙잡아 두는 잠금이 필요하다.
kw_add_host_test(trig_life SOURCES test_trig_life.c VARIANTS c01 c04 ${lines}
  DEFINES KW_TRIG_COUNT_WALK KW_TRIG_SEAM_OWNER KW_TRIG_SEAM_FREE CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_life_nomod SOURCES test_trig_life.c VARIANTS c04 ${lines} WITHOUT KW_CFG_MODULES
  DEFINES KW_TRIG_COUNT_WALK KW_TRIG_SEAM_OWNER KW_TRIG_SEAM_FREE CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
kw_add_host_test(trig_soft_model SOURCES test_trig_model.c VARIANTS c01 c04-swlock ${soft}
  DEFINES KW_TRIG_COUNT_WALK CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_TRIG_STATS=1)
