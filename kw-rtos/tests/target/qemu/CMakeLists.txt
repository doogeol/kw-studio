# Test firmware for the machines of QEMU (boards qemu_*): one Cortex-M3, M4 or M7 core. The programs are those of
# ../kernel and ../layout, which run on scripts/kwemu as well, and some that need ARMv7-M. Runner: tests/emu/qemu/.
# Cortex-M3, M4 또는 M7 코어 하나를 쓰는 QEMU 장비(qemu_* 보드)용 테스트 펌웨어다. scripts/kwemu에서도 실행하는 ../kernel과
# ../layout의 프로그램 및 ARMv7-M이 필요한 일부 프로그램을 쓴다. 실행기는 tests/emu/qemu/에 있다.
#
# QEMU is optional: without it the images are built all the same, and no test is registered.
# QEMU는 선택 사항이다. 없어도 이미지는 빌드하고 테스트는 등록하지 않는다.
find_program(KW_QEMU_ARM qemu-system-arm)
mark_as_advanced(KW_QEMU_ARM)
if(NOT KW_QEMU_ARM)
  message(STATUS "kw-rtos: no qemu-system-arm: the test firmware is built, but the tests qemu.* are left out")
endif()
# The machine stands in the runner of the board, once: kw run and the tests start the same one.
# 장비는 보드의 실행기에 한 번만 지정한다. kw run과 테스트가 같은 장비를 시작한다.
if(NOT KW_RUNNER_RUN MATCHES "-M ([a-z0-9-]+)")
  message(FATAL_ERROR "Board ${KW_BOARD}: KW_RUNNER_RUN names no machine (-M ...)")
endif()
set(machine ${CMAKE_MATCH_1})

# What differs with the chip. MPS2: programs that drive a timer of the CMSDK themselves, that load modules into code RAM or that
# move the image within it. The STM32F205 has other timers, and its "code RAM" is flash.
# 칩별 차이다. MPS2에는 CMSDK 타이머를 직접 구동하거나 code RAM에 모듈을 로드하거나 그 안에서 이미지를 옮기는 프로그램이 있다.
# STM32F205는 타이머가 다르고 "code RAM"은 플래시다.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
set(start ${components})                            # of the programs that have the hooks of soc and board themselves
                                                    # soc와 board 훅을 직접 구현하는 프로그램용 구성 요소
if("mps2" IN_LIST KW_SOC_CHAIN)
  set(MPS2 ON)
  set(bench bench.overlay.dts)
  set(line KW_DT_TIMER0_IRQ)
  set(clock_hz 25000000)
  set(fast_hz 6000000)
  set(level_1 0x20)                                 # 3 bits of priority
                                                    # 우선순위 3비트
else()
  set(MPS2 OFF)
  set(bench bench_stm32.overlay.dts)
  set(line KW_DT_TIM2_IRQ)
  set(clock_hz 120000000)
  set(fast_hz 28800000)
  set(level_1 0x10)                                 # 4 bits
                                                    # 4비트
  add_compile_definitions(TEST_NO_BUS_ERRORS)       # QEMU lets every access of this machine pass: ../kernel/test_image.h
                                                    # QEMU는 이 머신의 모든 접근을 허용한다(../kernel/test_image.h 참고).
  list(APPEND components board)                     # the clock hook
                                                    # 클록 훅
endif()
# A tick every 6000 cycles of the 25 MHz of the MPS2, or as long on another chip: 7500 instructions with shift=5 of the runner;
# threads of one priority change at every tick.
# MPS2에서는 25 MHz 클록의 6000사이클마다 틱이 발생한다. 다른 칩에서도 틱 간격은 같다. 실행기 설정이 shift=5이면 한 틱은 명령어
# 7500개에 해당한다. 우선순위가 같은 스레드는 틱마다 교대한다.
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=${fast_hz} KW_CFG_HANDLER_STACK_SIZE=512 KW_CFG_TIME_SLICE_TICKS=1)

# qemu_image(<name> <source>... [DEFINES <macro>[=<value>]...] [<arguments of kw_add_image>])
#   The program with bench.c: TEST_LINE is the line of the first timer.
# qemu_image(<name> <source>... [DEFINES <macro>[=<value>]...] [<arguments of kw_add_image>])는 bench.c를 포함해 프로그램을
# 빌드한다. TEST_LINE은 첫 번째 타이머의 인터럽트 라인이다.
function(qemu_image name)
  cmake_parse_arguments(A "" "" "DEFINES;CONFIG;DT_OVERLAYS" ${ARGN})
  kw_add_image(${name} COMPONENTS ${components}
    SOURCES ${A_UNPARSED_ARGUMENTS} bench.c CONFIG ${small} ${A_CONFIG} PIN ${KW_PINS_ONE_CORE}
    DT_OVERLAYS ${bench} ${A_DT_OVERLAYS})
  qemu_defines(${name} TEST_LINE=${line} ${A_DEFINES})
endfunction()

# qemu_defines(<image> <macro>[=<value>]...): for every source of the image
# qemu_defines(<이미지> <매크로>[=<값>]...)는 이미지의 모든 소스에 적용한다
function(qemu_defines image)
  get_property(targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE ${ARGN})
  endforeach()
endfunction()

# One test of each kind: target check-qemu-quick, a second of CPU for each board.
# check-qemu-quick 타깃은 종류마다 테스트 하나씩 실행하며 보드마다 CPU 시간 1초가 든다.
set(quick kern_app kern_faults_0 kern_mask_basepri kern_fpu kern_edge kern_app_guard kern_suite_kernel layout kern_lib kern_drv)

# qemu_test(<name> <image> [<argument of run_qemu.py>...])
# qemu_test(<이름> <이미지> [<run_qemu.py 인수>...])
function(qemu_test name image)
  if(image IN_LIST KW_BOARD_SKIP_IMAGES)              # board.cmake says why
                                                      # 이유는 board.cmake에 나와 있다.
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
# suite_image(<이름> <소스>... <kw_add_image 인수>)로 하네스를 포함한 테스트 모음을 만든다. suite_test(<이름> <n> [<인수>...])는
# 최소 n개가 실행됐는지 확인한다. 누락을 막기 위해 작성 당시의 테스트 수를 쓴다. suite.c가 모음의 목록과 비교한다.
function(suite_image name)
  kw_add_image(${name} COMPONENTS ${components} fmt SOURCES suite.c ${ARGN} PIN ${KW_PINS_ONE_CORE}
    DT_OVERLAYS ${bench})
  get_property(targets GLOBAL PROPERTY KW_SET_${name}_TARGETS)
  foreach(target ${targets})
    target_include_directories(${target} BEFORE PRIVATE suite ${KW_ROOT}/tests/harness)
    target_compile_options(${target} PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/suite/suite.h"
                           "$<$<COMPILE_LANGUAGE:C>:-Wno-type-limits;-Wno-format>")     # comparisons with the number of cores, here 1
                               # 코어 수와 비교한다. 여기서는 1이다
  endforeach()
endfunction()
macro(suite_test name tests)
  math(EXPR less "${tests} - 1")
  qemu_test(${name} ${name} shift=5,7 "expect=kw_test_failures:0,kw_test_checks:>50,tests_run:>${less}" ${ARGN})
endmacro()
# ---- the heap. KW_QEMU_HEAP_ONLY: nothing else, for the boards of ../heap/boards (tests/tools/test_heap_boards.py)
# 힙을 시험한다. ../heap/boards의 보드는 KW_QEMU_HEAP_ONLY로 나머지를 제외한다(tests/tools/test_heap_boards.py)
include(../heap/images.cmake)
if(KW_QEMU_HEAP_ONLY)
  return()
endif()

# ---- the whole kernel, with ticks on different instructions
# 서로 다른 명령에서 틱이 발생할 때의 전체 커널
qemu_image(kern_app ../kernel/app.c)
qemu_test(kern_app kern_app shift=5,6,7 expect=started:1,stage:3,lines_seen:3)

# ---- faults: every kind with its record, and its ends (faults.c)
# 모든 종류의 폴트와 각각의 기록 및 종료 방식(faults.c)
set(ends 0 1 2 3 4 6 7)
set(basepri_ends 1 2 3 6)
if(NOT MPS2)                                        # all others begin with bus errors
                                                    # 나머지는 모두 버스 오류로 시작한다.
  set(ends 7)
  set(basepri_ends)
endif()
foreach(last ${ends})
  set(config)
  set(least 10)
  if(last EQUAL 2)
    set(config CONFIG KW_CFG_DRIVER_MODEL=0)        # the program has the handler of the line
                                                    # 프로그램에 라인 핸들러가 있다
  elseif(last EQUAL 7)
    set(least 0)                                    # this one ends in main()
                                                    # 이 경우 main()에서 끝난다
  endif()
  qemu_image(kern_faults_${last} faults.c DEFINES LAST=${last} ${config})
  qemu_test(kern_faults_${last} kern_faults_${last} expect=kinds:>${least},failed_at:0)
endforeach()
if(KW_CPU_ISA STREQUAL "v7m-fp")
  # A CPU with an FPU that the firmware switches off, an earlier stage had it on: an FP instruction is a fault of the thread.
  # CPU의 FPU를 이전 단계에서 켰다가 펌웨어가 끈다. FP 명령은 스레드 폴트가 된다.
  qemu_image(kern_faults_nofpu faults.c DEFINES LAST=0 CONFIG KW_CFG_FPU=0)
  qemu_test(kern_faults_nofpu kern_faults_nofpu entry=bench_entry expect=kinds:12,failed_at:0)
endif()

# ---- the kernel masks with BASEPRI instead of PRIMASK: all levels of the devicetree but 0
# ---- 커널은 PRIMASK 대신 BASEPRI를 써서 devicetree의 우선순위 중 0을 제외한 모든 단계를 마스킹한다.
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
  # 두 레지스터 각각과 초기 Cortex-M7의 정오표 대응 방식으로 무엇이 마스킹되는지 확인한다.
  qemu_image(kern_mask_primask mask.c CONFIG KW_CFG_DRIVER_MODEL=0)
  qemu_image(kern_mask_basepri mask.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_KERNEL_IRQ_PRIO=0x60)
  qemu_image(kern_mask_erratum mask.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_KERNEL_IRQ_PRIO=0x60 KW_CFG_ARM_M7_BASEPRI_ERRATUM=1)
  foreach(kind primask basepri erratum)
    qemu_test(kern_mask_${kind} kern_mask_${kind} shift=4,5,6 expect=failed_at:0,rounds:2000)
  endforeach()
endif()

# ---- FP registers of threads and handlers
# 스레드와 핸들러의 FP 레지스터
if(KW_CPU_ISA STREQUAL "v7m-fp")
  set(fpu KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=2048)
  qemu_image(kern_fpu fpu.c CONFIG ${fpu})
  qemu_image(kern_fpu_basepri fpu.c CONFIG ${fpu} ${basepri})
  foreach(image kern_fpu kern_fpu_basepri)
    qemu_test(${image} ${image} shift=5,6,7 expect=failed_at:0,lost:0,nested:+,kills:20)
  endforeach()
endif()

# ---- the stack guard (MPU): threads that overflow, and one that has just too little left for a switch
# 스택 가드(MPU)로 오버플로한 스레드들과 전환에 필요한 공간이 조금 모자란 스레드를 시험한다
set(guard KW_CFG_MPU_STACK_GUARD=1 KW_CFG_IDLE_STACK_SIZE=256)
set(highest 104)                                    # bytes above the bottom of the stack: guard, its alignment, one push or frame
                                                    # 스택 바닥부터 가드, 가드 정렬, push 또는 프레임 하나에 필요한 바이트 수
if(KW_CPU_ISA STREQUAL "v7m-fp")
  set(highest 290)
endif()
foreach(frame 1 2 3 5 6 7)
  set(saved saved:0,)
  if(frame EQUAL 7)                                 # guard.c: the overflow is found, the registers may lie below the guard
                                                    # guard.c에서 오버플로를 감지해도 레지스터가 가드 아래에 있을 수 있다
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
# 호스트의 커널 테스트 모음을 펌웨어로 실행한다. tests/kernel/test_{kernel,ipc,sched}.c와 하네스 suite.c를 쓴다. 호스트 메모리를
# 기준으로 작성한 모음이라 4 MB뿐인 이 장비에서는 보드의 budgets.conf에서 제외한다.
set(kernel_tests 22)
set(ipc_tests 6)
set(sched_tests 11)
foreach(area kernel ipc sched)
  set(pool)
  set(options ${suite})
  if(NOT area STREQUAL "sched")
    set(pool ${KW_ROOT}/tests/harness/kw_test_pool.c)
    list(FILTER options EXCLUDE REGEX "^KW_CFG_LOCK_STATS=")     # without them the locks are in place, as in a product
        # 이 기능들을 끄면 제품처럼 잠금을 인라인으로 쓴다
  endif()
  suite_image(kern_suite_${area} ${KW_ROOT}/tests/kernel/test_${area}.c ${pool}
    CONFIG ${options} KW_CFG_DRIVER_MODEL=0 KW_CFG_HANDLER_STACK_SIZE=1024)
  suite_test(kern_suite_${area} ${${area}_tests})
endforeach()

# ---- start code and single facts
# 시동 코드와 개별 조건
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
# 시동 코드가 이전 단계의 정보 블록을 처리하는 방식(../kernel/start.c)과 펌웨어에서 요청한 리셋을 확인한다.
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
                                                    # 리셋 뒤에는 아무도 다시 쓰지 않는다
qemu_test(kern_warm kern_warm ram=no expect=count:3,bits:65536,wrong:0)

# The first thread enables a line at once; the memory of a module is quiet when the functions of the loader say so.
# 첫 스레드가 즉시 라인을 활성화한다. 로더 함수가 모듈 메모리 사용 종료를 알린 뒤에는 접근이 없어야 한다.
qemu_image(kern_first ../kernel/first.c)
qemu_test(kern_first kern_first expect=r_first:0,r_later:0)
qemu_image(kern_pend ../kernel/pend.c CONFIG KW_CFG_DRIVER_MODEL=0)
qemu_test(kern_pend kern_pend expect=failed_at:0,rounds:200)
qemu_image(kern_range ../kernel/range.c CONFIG KW_CFG_MODULES=1)
qemu_test(kern_range kern_range shift=5,7 expect=rounds:24,stopped:24,left_locked:0,late:0,changed:0)

# ---- a complete firmware: the workers work and the samples of the sensor reach the logger
# 전체 펌웨어에서 작업 스레드가 동작하고 센서 샘플이 로거에 도달한다
kw_add_image(kern_demo COMPONENTS ${components} fw CONFIG KW_CFG_FW=1 SOURCES ${KW_ROOT}/samples/smp_demo/main.c demo_end.c PIN ${KW_PINS_ONE_CORE}
             DT_OVERLAYS ${bench})
qemu_test(kern_demo kern_demo expect=work_done[0]:+,samples_received:>25,last_sample:>25,kw_fault_count:0)

# ---- library and atomic operations
# 라이브러리와 원자 연산
kw_add_image(kern_lib COMPONENTS ${components} fmt SOURCES lib.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048 KW_CFG_FMT_LL=1)
qemu_test(kern_lib kern_lib expect=failed_at:0,copies:2484,texts:9,numbers:8)
# The guards of storage requests: the arithmetic of 32 bits, the RAM disk, the flash behind callbacks on its model.
# 저장 장치 요청의 보호 검사를 시험한다. 32비트 연산과 RAM 디스크, 콜백으로 연결된 플래시 모델을 사용한다.
kw_add_image(kern_ranges COMPONENTS ${components} guard SOURCES ranges.c ${KW_ROOT}/drivers/block/ramdisk.c
             ${KW_ROOT}/drivers/flash/spinor_cb.c ${KW_ROOT}/tests/models/spi_nor_model.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/tests/models ${KW_ROOT}/arch/sim)
endforeach()
qemu_test(kern_ranges kern_ranges expect=failed_at:0,done:1,spans:>40000,refused:>10000)
# The same for the eMMC subsystem, whose checks are asked directly: this board has no eMMC host.
# eMMC 서브시스템에도 같은 검사를 한다. 이 보드에는 eMMC 호스트가 없어 검사 함수를 직접 호출한다.
kw_add_image(kern_ranges_emmc COMPONENTS ${components} guard SOURCES ranges_emmc.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=2048 KW_CFG_EMMC=1)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_emmc_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/drivers)
endforeach()
qemu_test(kern_ranges_emmc kern_ranges_emmc expect=failed_at:0,done:1,asked:>20000,refused:>10000)
# And for the SPI NOR driver, which the test compiles itself, on a bus that is not there.
# SPI NOR 드라이버도 마찬가지다. 테스트에서 직접 컴파일하고 실제 버스 없이 실행한다.
kw_add_image(kern_ranges_nor COMPONENTS ${components} guard SOURCES ranges_nor.c ${KW_ROOT}/drivers/flash/spi_nor_parts.c
             PIN ${KW_PINS_ONE_CORE} CONFIG KW_CFG_HANDLER_STACK_SIZE=2048)
get_property(targets GLOBAL PROPERTY KW_SET_kern_ranges_nor_TARGETS)
foreach(target ${targets})
  target_include_directories(${target} PRIVATE ${KW_ROOT}/drivers)
endforeach()
qemu_test(kern_ranges_nor kern_ranges_nor expect=failed_at:0,done:1,pairs:>3000,refused:>2000)
# And for partitions, driver ramdev and the areas that are closed for writing.
# 파티션, ramdev 드라이버와 쓰기 금지 영역에도 적용한다.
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
                                                         # 모듈이 호출하는 함수를 사용한다
  qemu_image(kern_atomic_up atomic.c CONFIG ${atomic})
  kw_add_image(kern_atomic_native COMPONENTS ${components} SOURCES atomic.c bench.c CONFIG ${small} ${atomic}
               PIN KW_CFG_NUM_CORES=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE DT_OVERLAYS bench.overlay.dts)
  qemu_defines(kern_atomic_native TEST_LINE=KW_DT_TIMER0_IRQ)
  foreach(backend up native)
    qemu_test(kern_atomic_${backend} kern_atomic_${backend} shift=4,5 expect=failed_at:0,lost:0,handled:+)
  endforeach()

  # ---- the driver core with real lines
  # 실제 인터럽트 라인을 쓰는 드라이버 코어
  kw_add_image(kern_drv COMPONENTS ${components} SOURCES drv.c CONFIG ${small} KW_CFG_CPU_HZ=25000000 PIN ${KW_PINS_ONE_CORE}
               DT_OVERLAYS drv.overlay.dts)
  qemu_test(kern_drv kern_drv shift=5,6 expect=failed_at:0,runs[0]:100,runs[1]:100,others:+)
endif()

# ---- the chip select of a flash, on a bus that is a program: this machine has no SPI controller of a kind that the tree knows
# 프로그램으로 구현한 버스에서 플래시의 칩 선택을 시험한다. 이 장비에는 트리가 지원하는 SPI 컨트롤러가 없다
kw_add_image(kern_spi_guard COMPONENTS ${components} SOURCES spi_guard.c CONFIG ${small} KW_CFG_HANDLER_STACK_SIZE=1024
             PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS spi_guard.overlay.dts)
qemu_test(kern_spi_guard kern_spi_guard expect=failed_at:0,done:1,refused:5,tripped:3,guests:20)

# ---- the commands of an eMMC, with a host that is a program
# 프로그램으로 구현한 호스트에서 eMMC 명령을 시험한다
kw_add_image(kern_mmc_guard COMPONENTS ${components} SOURCES mmc_guard.c CONFIG ${small} KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_EMMC=1
             PIN ${KW_PINS_ONE_CORE} DT_OVERLAYS mmc_guard.overlay.dts)
qemu_test(kern_mmc_guard kern_mmc_guard expect=failed_at:0,done:1,jumped:4,refused:61,guests:20)

if(MPS2)
  # ---- the soft stage of the triggers: its line has the priority of the context switch and of the tick
  # 트리거 소프트 단계의 라인은 문맥 전환 및 틱과 우선순위가 같다
  kw_add_image(kern_trig_soft COMPONENTS ${components} trig SOURCES ../trig/soft.c PIN ${KW_PINS_ONE_CORE}
               CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1 KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=1024
               DT_OVERLAYS ../trig/qemu.overlay.dts)
  qemu_test(kern_trig_soft kern_trig_soft expect=failed_at:0,order_frames:100,nested:90,drops:90,lates:30,sets:60,tick_frames:200,ticks_held:+)
endif()

# ---- the console: driver of the UART, with rings and without
# The receive ring holds the whole input: QEMU does not wait between two bytes as a line does.
# 콘솔의 UART 드라이버를 링이 있는 경우와 없는 경우로 나눠 시험한다. QEMU는 실제 통신선처럼 바이트 사이에 기다리지 않아 수신 링에
# 입력 전체가 들어가야 한다.
string(REPEAT "The quick brown fox jumps over the lazy dog. " 8 text)
foreach(rings 0 512)
  kw_add_image(kern_uart_${rings} COMPONENTS ${components} SOURCES uart.c PIN ${KW_PINS_ONE_CORE}
               CONFIG KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_SERIAL_RX_RING=${rings} KW_CFG_SERIAL_TX_RING=${rings})
  qemu_test(kern_uart_${rings} kern_uart_${rings} "input=${text}\\n" expect=failed_at:0,echoed:361
            "text=boot\\nline 00\\nline 01\\n|line 39\\n${text}\\nagain\\n|crash|end\\n")
endforeach()

# A byte that came before the receive interrupt was on.
# 수신 인터럽트를 켜기 전에 들어온 바이트 하나.
kw_add_image(kern_uart_early COMPONENTS ${components} SOURCES early.c PIN ${KW_PINS_ONE_CORE}
             CONFIG KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_SERIAL_RX_RING=0)
qemu_test(kern_uart_early kern_uart_early input=abcdef expect=failed_at:0,got:6)

# ---- applications
# 애플리케이션
set(driver cmsdk_uart)                              # their console is the UART of the machine
                                                    # 콘솔은 장비의 UART다
if(NOT MPS2)
  set(driver stm32_usart)
endif()
if(EXISTS ${KW_ROOT}/drivers/serial/${driver}.c)
  include(${CMAKE_CURRENT_SOURCE_DIR}/native.cmake)
endif()

# ---- drivers of controllers that these machines do not have: built for this CPU, linted and measured, run by nobody
# 이 장비에 없는 컨트롤러의 드라이버는 이 CPU용으로 빌드하고 정적 검사와 측정만 하며 실행하지 않는다
if(MPS2)
  add_subdirectory(../dma250 dma250)
  add_subdirectory(../dma dma)
endif()

# ---- planted defects: the programs above must find them
# 위 프로그램들이 의도적으로 심은 결함을 찾아내야 한다
if(KW_QEMU_ARM)
  add_test(NAME qemu.planted
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/planted.py ${machine} ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
  set_tests_properties(qemu.planted PROPERTIES LABELS qemu TIMEOUT 1200 SKIP_RETURN_CODE 77 RESOURCE_LOCK kw_qemu)
endif()

# check-qemu: builds the images and runs every test of this directory; check-qemu-quick: one of each kind.
# check-qemu는 이미지를 빌드하고 이 디렉터리의 모든 테스트를 실행한다. check-qemu-quick은 종류마다 하나씩 실행한다.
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
