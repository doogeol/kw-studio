# What only a CPU of ARMv7-M has: faults with exceptions of their own, BASEPRI, LDREX and STREX on one core. Included by the
# CMakeLists.txt beside it on the boards with such cores. The programs are those of ../qemu, which run on one core, with
# two timers of the same kind (timers.overlay.dts, tests/emu/kernel/cmsdk.py); app.c runs with several.
# ARMv7-M CPU 전용 기능인 별도 예외가 있는 폴트, BASEPRI, 단일 코어의 LDREX와 STREX를 다룬다. 이 코어가 있는 보드에서는 같은
# 디렉터리의 CMakeLists.txt가 이 파일을 포함한다. ../qemu의 프로그램들은 같은 종류의 타이머 두 개(timers.overlay.dts,
# tests/emu/kernel/cmsdk.py)를 쓰고 단일 코어에서 실행한다. app.c는 여러 코어에서 실행한다.
set(basepri KW_CFG_KERNEL_IRQ_PRIO=0x20)                 # masks the levels 1 to 7 of the devicetree
                                                         # devicetree의 레벨 1~7을 마스킹한다

if(KW_BOARD STREQUAL "emu_m3")
  # ---- the kernel masks with BASEPRI instead of PRIMASK, on several cores
  # 여러 코어에서 커널이 PRIMASK 대신 BASEPRI로 마스킹한다
  foreach(cores 2 4)
    kern_image(kern_basepri_${cores} app.c ${cores} CONFIG ${basepri})
    foreach(schedule lockstep cycles random)
      kern_test(kern_basepri_${cores}_${schedule} run_kernel.py kern_basepri_${cores} --schedule ${schedule})
    endforeach()
  endforeach()
  kern_image(kern_ipi_basepri ipi.c 2 CONFIG ${basepri})
  kern_test(kern_ipi_basepri run_checks.py kern_ipi_basepri ipi=300 expect=rounds:3000,woken:+)
  kern_image(kern_cputime_2 cputime.c 2)
  kern_test(kern_cputime_2 run_checks.py kern_cputime_2 schedule=cycles expect=failed_at:0,busy_us:+)
  return()
endif()

# v7m_image(<name> <program of ../qemu> [DEFINES <macro>[=<value>]...] [CONFIG <option>=<value>...])
# v7m_image(<이름> <../qemu의 프로그램> [DEFINES <매크로>[=<값>]...] [CONFIG <옵션>=<값>...])
function(v7m_image name program)
  cmake_parse_arguments(A "" "" "DEFINES;CONFIG" ${ARGN})
  kern_image(${name} "../qemu/${program};../qemu/bench.c" 1 CONFIG ${A_CONFIG} DT_OVERLAYS timers.overlay.dts)
  kern_defines(${name} TEST_LINE=KW_DT_TIMER0_IRQ ${A_DEFINES})
endfunction()

kern_image(kern_basepri_1 app.c 1 CONFIG ${basepri})
kern_test(kern_basepri_1 run_kernel.py kern_basepri_1 --schedule cycles)
# A DWT unit without the cycle counter: the start leaves it alone.
# 사이클 카운터가 없는 DWT 장치는 시동할 때 건드리지 않는다.
kern_test(kern_no_cycle_counter run_checks.py kern_basepri_1 counter=no line=700 expect=started:1,stage:3)
kern_image(kern_prio_basepri prio.c 1 ${prio} ${basepri})
kern_test(kern_prio_basepri run_checks.py kern_prio_basepri expect=failed_at:0,orders:8,served:64)

# ---- the CPU time of threads: the cycle counter is that of the DWT unit
# 스레드의 CPU 시간은 DWT 장치의 사이클 카운터로 잰다
kern_image(kern_cputime_1 cputime.c 1)
kern_test(kern_cputime_1 run_checks.py kern_cputime_1 schedule=cycles expect=failed_at:0,busy_us:+)

# ---- every kind of fault with its record, and the faults behind which nothing can go on (LAST: ../qemu/faults.c)
# 모든 종류의 폴트와 기록, 이후 아무것도 진행할 수 없는 폴트(LAST는 ../qemu/faults.c 참조)
foreach(last 0 1 2 3 4 6)
  set(config)
  if(last EQUAL 2)
    set(config KW_CFG_DRIVER_MODEL=0)                    # the program has the handler of the line
                                                         # 프로그램에 라인 핸들러가 있다
  endif()
  v7m_image(kern_faults_${last} faults.c DEFINES LAST=${last} CONFIG ${config})
  kern_test(kern_faults_${last} run_checks.py kern_faults_${last} steps=5000000 expect=kinds:+,failed_at:0)
endforeach()
foreach(last 1 2 3 6)
  set(config ${basepri})
  if(last EQUAL 2)
    list(APPEND config KW_CFG_DRIVER_MODEL=0)
  endif()
  v7m_image(kern_faults_basepri_${last} faults.c DEFINES LAST=${last} CONFIG ${config})
  kern_test(kern_faults_basepri_${last} run_checks.py kern_faults_basepri_${last} steps=5000000 expect=kinds:+,failed_at:0)
endforeach()

# ---- what is masked, with either register; time, priorities and code in RAM
# Every request wakes a thread, which takes about 700 cycles: with more between them the main thread gets its turn, too.
# 각 레지스터로 마스킹하는 대상, 시간, 우선순위와 RAM의 코드를 확인한다. 요청마다 스레드를 깨우는 데 약 700사이클이 걸린다. 요청
# 간격이 더 길면 주 스레드도 실행 기회를 얻는다.
v7m_image(kern_mask_primask mask.c DEFINES BENCH_LINE_CYCLES=1501u CONFIG KW_CFG_DRIVER_MODEL=0)
v7m_image(kern_mask_basepri mask.c DEFINES BENCH_LINE_CYCLES=1501u CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_KERNEL_IRQ_PRIO=0x60)
foreach(kind primask basepri)
  kern_test(kern_mask_${kind} run_checks.py kern_mask_${kind} schedule=cycles expect=failed_at:0,rounds:2000)
endforeach()
v7m_image(kern_cpu cpu.c CONFIG KW_CFG_CPU_HZ=25000000)
kern_test(kern_cpu run_checks.py kern_cpu schedule=cycles expect=failed_at:0,cycles_per_tick:25000)

# ---- the atomic operations of one core, with the interrupts masked and with LDREX and STREX, which need no monitor of the
# bus there
# 단일 코어의 원자 연산을 인터럽트 마스킹 방식과 LDREX 및 STREX 방식으로 시험한다. 단일 코어에서는 버스 모니터가 필요 없다
foreach(backend UP NATIVE)
  set(image kern_atomic_${backend})
  kw_add_image(${image} COMPONENTS ${components} SOURCES ../qemu/atomic.c ../qemu/bench.c
               CONFIG ${small} KW_CFG_DRIVER_MODEL=0 KW_CFG_MODULES=1
               PIN KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend} DT_OVERLAYS timers.overlay.dts)
  kern_defines(${image} TEST_LINE=KW_DT_TIMER0_IRQ ADDS=12000u)
  kern_test(${image} run_checks.py ${image} schedule=cycles expect=failed_at:0,lost:0,handled:+)
endforeach()
kw_add_image(kern_app_native COMPONENTS ${components} SOURCES app.c CONFIG ${small}
             PIN KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
kern_test(kern_app_native run_kernel.py kern_app_native --schedule cycles)
