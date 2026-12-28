# The kernel and the start code as machine code on scripts/kwemu. stub.S stands for whatever runs before a firmware: it
# parks the other cores, writes the information block and enters the image. Runners: tests/emu/kernel/.
# scripts/kwemu에서 커널과 시동 코드를 기계어로 실행한다. stub.S가 펌웨어 이전 단계 역할을 맡아 다른 코어를 대기시키고 정보 블록을
# 쓴 뒤 이미지에 진입한다. 실행기는 tests/emu/kernel/에 있다.
#
# Every test runs on the board that describes its machine: emu_m0 and emu_m3 have everything that needs several cores, a
# board with one core the kernel on that one, a board whose cores have an MPU the guard and the start through VTOR. What
# only ARMv7-M has: ../v7m.
# 각 테스트는 해당 장비를 기술한 보드에서 실행한다. emu_m0과 emu_m3에서는 멀티코어가 필요한 모든 기능을, 단일 코어 보드에서는 그
# 코어의 커널을, MPU가 있는 코어의 보드에서는 가드와 VTOR를 통한 시동을 시험한다. ARMv7-M 전용 기능은 ../v7m 참조.
set(stub ${CMAKE_CURRENT_BINARY_DIR}/stub.elf)
add_custom_command(OUTPUT ${stub}
  COMMAND ${CMAKE_C_COMPILER} -mcpu=cortex-m0 -mthumb -nostdlib -Wl,-Ttext=0,--entry=0,--fatal-warnings
          -o ${stub} ${CMAKE_CURRENT_SOURCE_DIR}/stub.S
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/stub.S
  COMMENT "Stub that starts the test firmware" VERBATIM)
add_custom_target(kern_stub ALL DEPENDS ${stub})
set_property(GLOBAL APPEND PROPERTY KW_EMU_TARGETS kern_stub)
set_property(GLOBAL PROPERTY KW_EMU_STUB ${stub})

set(components kernel work arch arch_kernel arch_common soc boot libc crc)
# A tick every 6000 cycles; threads of one priority change at every tick. With 3000 the tick handler and the switch that
# it asks for leave no time for threads, when four cores contend for the kernel lock ('cycles' schedule).
# 6000사이클마다 틱이 발생하고 같은 우선순위의 스레드들은 매 틱마다 교대한다. 3000이면 코어 4개가 커널 잠금을 두고 경합할
# 때('cycles' 스케줄) 틱 핸들러와 그에 따른 전환 때문에 스레드가 실행할 시간이 남지 않는다.
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_CPU_HZ=6000000 KW_CFG_HANDLER_STACK_SIZE=512 KW_CFG_TIME_SLICE_TICKS=1)

# kern_image(<name> <source> <number of cores> [<argument of kw_add_image>...]): the overlay gives the board the cores
# kern_image(<이름> <소스> <코어 수> [<kw_add_image 인수>...])에서 오버레이가 보드의 코어를 지정한다
function(kern_image name source cores)
  cmake_parse_arguments(A "" "" "CONFIG;DT_OVERLAYS;PIN" ${ARGN})
  if(cores GREATER 2)
    list(APPEND A_DT_OVERLAYS cpus${cores}.overlay.dts)
  endif()
  set(more)
  if(A_DT_OVERLAYS)
    list(APPEND more DT_OVERLAYS ${A_DT_OVERLAYS})
  endif()
  if(cores GREATER 1)
    list(APPEND more PIN KW_CFG_NUM_CORES=${cores} ${A_PIN})
  else()
    list(APPEND more PIN ${KW_PINS_ONE_CORE} ${A_PIN})
  endif()
  kw_add_image(${name} COMPONENTS ${components} SOURCES ${source} CONFIG ${small} ${A_CONFIG} ${more})
endfunction()

# kern_test(<name> <runner> <image> [<argument>...])
# kern_test(<이름> <실행기> <이미지> [<인수>...])
function(kern_test name runner image)
  add_test(NAME emu.${name}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/kernel/${runner} ${stub} $<TARGET_FILE:${image}.elf> ${ARGN})
  set_tests_properties(emu.${name} PROPERTIES LABELS emu TIMEOUT 600)
endfunction()

# kern_defines(<image> <macro>[=<value>]...): for every source of the image
# kern_defines(<이미지> <매크로>[=<값>]...)는 이미지의 모든 소스에 적용한다
function(kern_defines image)
  get_property(targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE ${ARGN})
  endforeach()
endfunction()

# ---- the kernel on one core; other cores of the chip stay in the stub
# 코어 하나에서 커널을 실행하고 칩의 다른 코어는 스텁에 남긴다
kern_image(kern_app_1 app.c 1)
kern_test(kern_app_1 run_kernel.py kern_app_1)

# ---- the priorities of four device lines in one word of the interrupt controller
# 인터럽트 컨트롤러의 한 워드에 들어가는 장치 라인 4개의 우선순위
set(prio DT_OVERLAYS prio.overlay.dts CONFIG KW_CFG_DRIVER_MODEL=0)
kern_image(kern_prio prio.c 1 ${prio})
kern_test(kern_prio run_checks.py kern_prio expect=failed_at:0,orders:8,served:64)

# ---- how deep the handlers of the kernel and of three priorities of device lines go; the rule for the size of the handler
# stack in drivers/core/kw_irq.c rests on it
# 커널 핸들러와 우선순위가 3종류인 장치 라인 핸들러의 최대 스택 깊이다. drivers/core/kw_irq.c의 핸들러 스택 크기 규칙이 이에
# 근거한다
set(hstack DT_OVERLAYS lines.overlay.dts CONFIG KW_CFG_HANDLER_STACK_SIZE=1024 KW_CFG_CPU_HZ=24000000)
kern_image(kern_hstack_1 hstack.c 1 ${hstack})
set(deepest --limit line=184 --limit one-level=512)       # the numbers of that rule
                                                          # 이 규칙에 쓰는 수치
kern_test(kern_hstack_1 run_stack.py kern_hstack_1 ${deepest})

# ---- the least stack at every alignment, the longest delay
# 각 정렬에서 최소 스택과 최대 지연
kern_image(kern_limits limits.c 1)
kern_test(kern_limits run_checks.py kern_limits expect=failed_at:0,stacks_ok:65,killed:65,returned:0)

if(KW_BOARD MATCHES "^emu_m(0p|3)$")
  # Cortex-M0+ and M3: VTOR, MPU. The board emu_m0p has the guard in every image.
  # Cortex-M0+와 M3에서 VTOR와 MPU를 쓴다. emu_m0p 보드는 모든 이미지에 가드가 있다.
  set(guard CONFIG KW_CFG_MPU_STACK_GUARD=1 KW_CFG_IDLE_STACK_SIZE=192)
  foreach(cores 1 2)
    foreach(frame 1 2 3 5)
      kern_image(kern_guard_${cores}_${frame} guard.c ${cores} ${guard})
      kern_defines(kern_guard_${cores}_${frame} FRAME_WORDS=${frame})
      kern_test(kern_guard_${cores}_${frame} run_guard.py kern_guard_${cores}_${frame})
    endforeach()
  endforeach()
  kern_image(kern_limits_guard limits.c 1 ${guard})
  kern_test(kern_limits_guard run_checks.py kern_limits_guard expect=failed_at:0,stacks_ok:65,killed:65,returned:0)
  # A thread with too little stack for a switch goes, not the system: every room between the stack pointer and the guard.
  # 스택 포인터와 가드 사이의 모든 여유 공간을 시험한다. 전환할 스택이 부족하면 해당 스레드만 종료되고 시스템은 계속 동작해야
  # 한다.
  kern_image(kern_edge edge.c 1 ${guard})
  kern_test(kern_edge run_checks.py kern_edge expect=failed_at:0,survived:392,removed:128)
  # The complete kernel with a guard that moves at every switch; the cores wait in the stub or in the image itself.
  # 전환할 때마다 가드가 이동하는 전체 커널이다. 코어들은 스텁이나 이미지 안에서 기다린다.
  kern_image(kern_app_2 app.c 2 ${guard})
  foreach(scenario plain direct)
    kern_test(kern_app_2_${scenario} run_kernel.py kern_app_2 --scenario ${scenario})
  endforeach()
  # The second core belongs to no image: it stays in the kw_arch_park of this one.
  # 두 번째 코어는 어느 이미지에도 속하지 않아 이 이미지의 kw_arch_park에 남는다.
  kern_test(kern_app_1_direct run_kernel.py kern_app_1 --scenario direct)
endif()
if(KW_CPU_ISA STREQUAL "v7m")
  include(v7m.cmake)
endif()
if(KW_BOARD STREQUAL "emu_m3_c16")
  # 16 cores, the most that the simulator is tested with: threads run on every one of them. The samples
  # of the sensor come from a thread that is pinned to core 1 and reach the logger on any core.
  # 시뮬레이터에서 시험하는 가장 많은 코어 수인 16개다. 모든 코어에서 스레드가 실행돼야 한다. 센서 샘플은 코어 1에 고정한
  # 스레드에서 나와 코어를 건너 로거에 도달한다.
  set(expect samples_received:+,last_sample:+,kw_fault_count:0)
  foreach(core RANGE 15)
    string(PREPEND expect work_done[${core}]:+,)
  endforeach()
  foreach(schedule lockstep cycles)
    kern_test(smp_demo_16_${schedule} run_checks.py smp_demo exit=any schedule=${schedule} steps=8000000 expect=${expect})
  endforeach()
endif()
if(NOT KW_BOARD MATCHES "^emu_m[03]$")
  return()
endif()

kern_image(kern_hstack_2 hstack.c 2 ${hstack})
kern_test(kern_hstack_2 run_stack.py kern_hstack_2 ${deepest})

# What the cores may share a word with. LDREX and STREX: the runner gives the bus a global exclusive monitor.
# 코어들이 워드를 공유할 때 쓸 수 있는 수단을 확인한다. LDREX와 STREX를 위해 실행기가 버스에 전역 배타 모니터를 제공한다.
set(backends SWLOCK SYNCLOCK)
if(KW_CPU_ISA STREQUAL "v7m")
  list(APPEND backends NATIVE)
endif()

# ---- the whole kernel on 2 to 4 cores, with every lock; what core 0 may find when it starts the others
# 코어 2~4개에서 모든 잠금 방식으로 전체 커널을 실행하고 코어 0이 나머지 코어를 시작할 때 마주칠 상황을 확인한다
foreach(cores 2 3 4)
  foreach(backend ${backends})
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
  if(NATIVE IN_LIST backends)
    # The default is the ticket lock: a test-and-set word would starve the third core.
    # 기본은 티켓 잠금이다. test-and-set 워드를 쓰면 세 번째 코어가 실행 기회를 얻지 못한다.
    kern_image(kern_sat_native_${cores} sat.c ${cores}
               CONFIG KW_CFG_ARM_SYSTICK=0 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
    foreach(schedule lockstep cycles)
      kern_test(kern_sat_native_${cores}_${schedule} run_sat.py kern_sat_native_${cores} --schedule ${schedule} --pauses 8)
    endforeach()
  endif()
  # The compiled lock against the model: its words lie in a region of their own, which the test watches.
  # 컴파일한 잠금과 모델을 대조한다. 잠금 워드는 테스트가 감시하는 전용 영역에 둔다.
  kern_image(kern_conf_${cores} sat.c ${cores} CONFIG KW_CFG_ARM_SYSTICK=0 DT_OVERLAYS shared.overlay.dts)
  kern_test(kern_conform_${cores} test_conform.py kern_conf_${cores})
endforeach()
# More cores than the image is built for: they stay in the stub. Fewer than the devicetree has: the image goes on without.
# 빌드 대상보다 많은 코어는 스텁에 남는다. devicetree보다 코어가 적으면 없는 코어 없이 이미지가 계속 동작한다.
kern_image(kern_surplus app.c 2 DT_OVERLAYS cpus4.overlay.dts)
kern_test(kern_surplus run_kernel.py kern_surplus)
kern_test(kern_app_1_alone run_kernel.py kern_app_1 --cores 1)

# ---- start: information block, boot context, the first thread, cores that are missing
# 시동 시 정보 블록, 부트 문맥, 첫 스레드, 빠진 코어를 확인한다
kern_image(kern_boot boot.c 2)
kern_test(kern_boot run_checks.py kern_boot steps=5000000
          expect=info_ok:1,cores:2,r_before:0,r_after:0,r_call:-3,r_thread:0,online:0)
# KW_CFG_BOOT is pinned: a build of the whole tree without it (-DKW_CFG_BOOT=0) keeps these images.
# The block names fewer cores than the image has: the others are not asked. More than the devicetree has: their gates would
# lie in RAM of the image. No valid block: core 0 alone.
# KW_CFG_BOOT를 고정해 트리 전체를 -DKW_CFG_BOOT=0으로 빌드해도 이 이미지들은 유지한다. 블록의 코어 수가 이미지보다 적으면 나머지
# 코어에는 요청하지 않는다. devicetree보다 많으면 해당 게이트 위치가 이미지 RAM 안에 들어간다. 유효한 블록이 없으면 코어 0만 쓴다.
kern_image(kern_info start.c 2 PIN KW_CFG_BOOT=1)
kern_test(kern_info run_checks.py kern_info expect=steps:13,has_info:1,cores:2,ready:0,bits:0,mask:3,online:3)
kern_test(kern_info_one_core run_checks.py kern_info block=cores:1 expect=has_info:1,cores:1,mask:1,online:1)
kern_image(kern_info_3 start.c 3 PIN KW_CFG_BOOT=1)
kern_test(kern_info_two_of_three run_checks.py kern_info_3 block=cores:2 expect=has_info:1,cores:2,mask:3)
kern_test(kern_info_more_cores run_checks.py kern_info block=cores:3 exit=0xF006 expect=steps:0,cores:0)
kern_test(kern_info_larger_chip run_checks.py kern_info cores=4 exit=0xF006)
# A chip with four cores and a stub that knows them all: two are asked, the others stay parked.
# 코어 4개인 칩에서 스텁은 모두 알고 있다. 두 개만 요청하고 나머지는 계속 대기시킨다.
kern_image(kern_info_chip4 start.c 2 DT_OVERLAYS cpus4.overlay.dts PIN KW_CFG_BOOT=1)
kern_test(kern_info_chip4 run_checks.py kern_info_chip4 expect=has_info:1,cores:2,mask:3,online:3)
kern_test(kern_info_version run_checks.py kern_info block=version:2,cores:9 expect=steps:13,has_info:0,cores:1,mask:1,online:1)
kern_test(kern_info_crc run_checks.py kern_info block=crc:0 expect=steps:13,has_info:0,cores:1,mask:1,online:1)
# Without a program at address 0: scripts/kwemu/bootstub.py has written the block. Without that the image is alone.
# 주소 0에 프로그램이 없으면 scripts/kwemu/bootstub.py가 블록을 써 둔다. 그것도 없으면 이미지만 있다.
kern_test(kern_direct run_checks.py kern_info start=direct expect=steps:13,has_info:1,cores:2,ready:0,bits:0,mask:3,online:3)
kern_test(kern_direct_no_block run_checks.py kern_info start=direct block=crc:0 expect=steps:13,has_info:0,cores:1,mask:1,online:1)
kern_test(kern_bootstub test_bootstub.py kern_info)
# A chip without such a stage: the image asks every core it is built for, whatever lies in RAM.
# 앞 단계가 없는 칩에서는 RAM 내용과 무관하게 빌드 대상인 모든 코어에 요청한다.
kern_image(kern_no_boot start.c 2 PIN KW_CFG_BOOT=0)
kern_test(kern_no_boot run_checks.py kern_no_boot start=direct block=crc:0 expect=steps:13,has_info:0,cores:2,mask:3,online:3)
# More cores than the devicetree has: where their gates would be is RAM of the image, which they must not even read.
# devicetree보다 코어가 많으면 추가 코어의 게이트 위치는 이미지 RAM이므로 해당 코어가 읽어서도 안 된다.
kern_test(kern_no_boot_larger_chip run_checks.py kern_no_boot start=direct cores=4 block=crc:0
          expect=steps:13,has_info:0,cores:2,mask:3,online:3)
# A board without a clock hook runs at the rate it is built for or not at all.
# 클록 훅이 없는 보드는 빌드 시 지정한 주파수로만 실행할 수 있다.
kern_test(kern_info_clock run_checks.py kern_info block=flags:0x20,clk_hz:6000000 expect=steps:13,ready:1,mask:3)
kern_test(kern_info_clock_wrong run_checks.py kern_info block=flags:0x20,clk_hz:8000000 exit=0xF006 expect=steps:0)
# A board with one sets its clock in every start, the last thing before main().
# 훅이 있는 보드는 시동할 때마다 main() 직전에 마지막으로 클록을 설정한다.
kern_image(kern_hook start.c 2 PIN KW_CFG_BOOT=1 KW_CFG_BOARD_CLOCK_INIT=1)
kern_test(kern_hook_reset_state run_checks.py kern_hook expect=steps:123,ready:0,mask:3)
kern_test(kern_hook_foreign_tree run_checks.py kern_hook block=flags:0x20,clk_hz:8000000 expect=steps:123,ready:0,mask:3)
kern_test(kern_hook_right_rate run_checks.py kern_hook block=flags:0x20,clk_hz:6000000 expect=steps:123,ready:1,mask:3)
kern_image(kern_hook_fails start.c 2 PIN KW_CFG_BOOT=1 KW_CFG_BOARD_CLOCK_INIT=1)
kern_defines(kern_hook_fails HOOK_RESULT=KW_EIO)
kern_test(kern_hook_fails run_checks.py kern_hook_fails exit=0xF006 expect=steps:12)
kern_image(kern_required start.c 2 PIN KW_CFG_BOOT=1 KW_CFG_BOOT_REQUIRE_INFO=1)
kern_test(kern_required run_checks.py kern_required expect=steps:13,has_info:1,mask:3)
kern_test(kern_required_missing run_checks.py kern_required block=crc:0 exit=0xF006 expect=steps:0)
# Three resets by the firmware: its request and its retained data come through, on both cores.
# 펌웨어가 세 번 리셋한다. 두 코어에서 요청과 보존 데이터가 모두 유지된다.
kern_image(kern_warm warm.c 2 PIN KW_CFG_BOOT=1)
kern_test(kern_warm run_checks.py kern_warm resets=3 expect=count:3,bits:65536,wrong:0)
kern_test(kern_warm_direct run_checks.py kern_warm start=direct resets=3 expect=count:3,bits:65536,wrong:0)

# The first thread enables a line at once, whichever core runs it; the self-test makes the start long.
# 어느 코어에서 실행하든 첫 스레드가 라인을 즉시 활성화한다. 자체 검사로 시동 시간이 길어진다.
kern_image(kern_first first.c 3 CONFIG KW_CFG_ATOMIC_SELFTEST=1)
kern_test(kern_first run_checks.py kern_first expect=r_first:0,r_later:0)
kern_test(kern_first_absent run_checks.py kern_first schedule=cycles absent=2 expect=r_first:0,r_later:0)
kern_image(kern_first_irq2 first.c 3 CONFIG KW_CFG_IRQ_CORE=2)
kern_test(kern_first_irq2 run_checks.py kern_first_irq2 expect=r_first:0,r_later:0)
kern_test(kern_first_irq2_slow run_checks.py kern_first_irq2 slow=2 expect=r_first:0,r_later:0)
# The core that takes the ticks or the device interrupts is missing: kw_fatal_hook(5), not a kernel without time.
# 틱이나 장치 인터럽트를 받는 코어가 없으면 kw_fatal_hook(5)를 호출한다. 시간 진행 없는 커널을 실행하면 안 된다.
kern_image(kern_tick1 app.c 3 CONFIG KW_CFG_TICK_CORE=1)
kern_test(kern_tick1 run_kernel.py kern_tick1)
kern_test(kern_tick1_absent run_checks.py kern_tick1 absent=1 exit=0xF005 steps=30000000)
kern_test(kern_irq2_absent run_checks.py kern_first_irq2 absent=2 exit=0xF005 steps=30000000)

# ---- a complete firmware: both cores work, the samples of the sensor reach the logger (one every million cycles)
# 전체 펌웨어에서 두 코어가 모두 동작하고 센서 샘플이 100만 사이클마다 하나씩 로거에 도달한다
kern_test(smp_demo run_checks.py smp_demo exit=any steps=8000000
          expect=work_done[0]:+,work_done[1]:+,samples_received:+,last_sample:+,kw_fault_count:0)

# ---- interrupts between cores
# No handler of a line after kw_arch_irq_disable() + kw_arch_irq_sync() from another core: with the driver core, and
# with a handler of the program, which sees more.
# 코어 간 인터럽트다. 다른 코어에서 kw_arch_irq_disable()과 kw_arch_irq_sync()를 차례로 호출한 뒤에는 해당 라인의 핸들러가
# 실행되면 안 된다. 드라이버 코어와 더 많은 상황을 볼 수 있는 프로그램 핸들러로 시험한다.
kern_image(kern_sync sync.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_image(kern_sync_own sync.c 2 CONFIG KW_CFG_ARM_SYSTICK=0 KW_CFG_DRIVER_MODEL=0)
kern_test(kern_sync run_checks.py kern_sync line=600 expect=v_late:0,rounds:3000,served:+)
foreach(gap 300 350 400 600)                             # 300: the interrupt core does little else
                                                         # 300이면 인터럽트 코어가 다른 일을 거의 하지 못한다
  kern_test(kern_sync_own_${gap} run_checks.py kern_sync_own seed=${gap} line=${gap}
            expect=v_start:0,v_end:0,v_late:0,v_alone:0,rounds:3000,served:+)
endforeach()
# A request for a line that software makes, on every core: kw_arch_irq_pend().
# An image for one core without a device has no lines at all: the overlay gives it some.
# 각 코어에서 kw_arch_irq_pend()로 라인을 소프트웨어 요청한다. 장치가 없는 단일 코어 이미지에는 라인이 하나도 없으므로 오버레이로
# 추가한다.
kern_image(kern_pend_1 pend.c 1 CONFIG KW_CFG_DRIVER_MODEL=0 DT_OVERLAYS lines.overlay.dts)
kern_test(kern_pend_1 run_checks.py kern_pend_1 expect=failed_at:0,rounds:200)
kern_image(kern_pend_2 pend.c 2 CONFIG KW_CFG_DRIVER_MODEL=0)
kern_test(kern_pend_2 run_checks.py kern_pend_2 expect=failed_at:0,rounds:400)
kern_image(kern_pend_irq2 pend.c 3 CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_IRQ_CORE=2)
kern_test(kern_pend_irq2 run_checks.py kern_pend_irq2 expect=failed_at:0,rounds:600)
# The thread moves to the interrupt core before its request arrives there.
# 요청이 도착하기 전에 스레드가 인터럽트 코어로 이동한다.
kern_image(kern_sync_move sync.c 2 CONFIG KW_CFG_ARM_SYSTICK=0 KW_CFG_DRIVER_MODEL=0)
kern_defines(kern_sync_move MOVES)
kern_test(kern_sync_move run_checks.py kern_sync_move ipi=1500 line=300
          expect=v_start:0,v_end:0,v_late:0,v_alone:0,rounds:300,served:+)
# A blocking call while the inter-processor interrupt of another core is still on its way.
# 다른 코어의 프로세서 간 인터럽트가 아직 도착하지 않았을 때 하는 블로킹 호출.
foreach(backend ${backends})
  kern_image(kern_ipi_${backend} ipi.c 2 CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
  foreach(late 0 300 1000)
    kern_test(kern_ipi_${backend}_${late} run_checks.py kern_ipi_${backend} ipi=${late} expect=rounds:3000,woken:+)
  endforeach()
endforeach()
# A chip that keeps the request until the handler takes it back: one that comes behind that point interrupts again.
# 핸들러가 요청을 거둘 때까지 칩이 유지한다. 그 뒤에 온 요청은 다시 인터럽트를 발생시킨다.
kern_image(kern_ipi_ack ipi.c 3)
kern_image(kern_app_2_ack app.c 2)
foreach(image kern_ipi_ack kern_app_2_ack)
  kern_defines(${image} KW_SOC_EMU_IPI_ACK)
endforeach()
foreach(schedule cycles random)                         # in lockstep the requests of two cores keep their distance
                                                        # 두 코어가 같은 보폭으로 실행되면 요청 간격이 유지된다
  kern_test(kern_ipi_ack_${schedule} run_checks.py kern_ipi_ack ack=yes schedule=${schedule} steps=60000000
            expect=rounds:3000,woken:+,calls:6000)
endforeach()
foreach(schedule lockstep random)
  kern_test(kern_app_2_ack_${schedule} run_kernel.py kern_app_2_ack --ack --schedule ${schedule})
endforeach()
kern_test(kern_app_2_ipi300 run_checks.py kern_app_2_SWLOCK ipi=300 line=700)
kern_test(kern_app_4_ipi600 run_checks.py kern_app_4_SWLOCK ipi=600 line=700)

# ---- the mutex: owner, queue, priorities and counts between any two critical sections
# 두 임계 구역 사이의 mutex 소유자, 큐, 우선순위와 횟수
foreach(cores 1 2 4)
  kern_image(kern_mutex_${cores} mutex.c ${cores})
endforeach()
kern_test(kern_mutex_1 run_mutex.py kern_mutex_1 --schedule cycles)
kern_test(kern_mutex_2_lockstep run_mutex.py kern_mutex_2)
kern_test(kern_mutex_2_random run_mutex.py kern_mutex_2 --schedule random)
kern_test(kern_mutex_4_random run_mutex.py kern_mutex_4 --schedule random --seed 2)

# ---- the memory of a module is quiet when the loader's functions say so
# 로더 함수가 모듈 메모리 사용이 끝났다고 알린 뒤에는 접근이 없어야 한다
foreach(cores 1 2 4)
  kern_image(kern_range_${cores} range.c ${cores} CONFIG KW_CFG_MODULES=1)
  foreach(schedule lockstep random)
    kern_test(kern_range_${cores}_${schedule} run_checks.py kern_range_${cores} schedule=${schedule}
              expect=rounds:24,stopped:24,left_locked:0,late:0,changed:0)
  endforeach()
endforeach()
kern_test(kern_range_2_ipi300 run_checks.py kern_range_2 ipi=300
          expect=rounds:24,stopped:24,left_locked:0,late:0,changed:0)

# ---- kw_atomic_set() against kw_atomic_add() of the other core, and the control that shows what a plain store does
# kw_atomic_set()과 다른 코어의 kw_atomic_add() 간 경합 및 일반 저장의 결과를 보여 주는 대조군
kern_image(kern_setrace setrace.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_test(kern_setrace run_checks.py kern_setrace expect=sets:2000,lost:0 steps=20000000)
if(NATIVE IN_LIST backends)                              # here a plain store is enough
                                                         # 여기서는 일반 저장으로 충분하다
  kern_image(kern_setrace_native setrace.c 2 CONFIG KW_CFG_ARM_SYSTICK=0 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_NATIVE)
  kern_test(kern_setrace_native run_checks.py kern_setrace_native expect=sets:2000,lost:0 steps=20000000)
endif()
kern_image(kern_setrace_control setrace.c 2 CONFIG KW_CFG_ARM_SYSTICK=0)
kern_defines(kern_setrace_control PLAIN_SET)
kern_test(kern_setrace_control run_checks.py kern_setrace_control expect=sets:2000,lost:+ steps=20000000)

# ---- the self-test, and the control: a lock cell that lets everybody in
# 자체 검사와 모든 코어의 진입을 허용하는 잠금 셀 대조군
kern_image(kern_selftest first.c 2 CONFIG KW_CFG_ATOMIC_SELFTEST=1 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SYNCLOCK)
kern_test(kern_selftest run_checks.py kern_selftest expect=r_first:0)
kern_test(kern_selftest_control run_checks.py kern_selftest cell=open exit=0xF005)
if(NATIVE IN_LIST backends)                              # and a bus without the monitor that LDREX and STREX need
                                                         # LDREX와 STREX에 필요한 모니터가 없는 버스도 포함한다
  kern_test(kern_selftest_native run_checks.py kern_app_2_NATIVE monitor=no exit=0xF005)
endif()

# ---- the time of the kernel from a timer device: the tickless clock on 1 and 2 cores, and the tick itself. The runner
# measures what the handler stack needs then, and compares it with the rule of drivers/core/kw_irq.c. 6 MHz are not enough
# for what these threads and timers do on two cores of a Cortex-M0.
# 타이머 장치로 커널 시간을 제공한다. 코어 1개와 2개에서 틱리스 클록과 틱 자체를 시험한다. 실행기가 이때 필요한 핸들러 스택 크기를
# 측정해 drivers/core/kw_irq.c의 규칙과 비교한다. Cortex-M0 코어 2개에서 이 스레드와 타이머를 실행하기에는 6 MHz가 부족하다.
foreach(cores 1 2)
  kern_image(kern_systimer_${cores} systimer.c ${cores} DT_OVERLAYS systimer.overlay.dts
             CONFIG KW_CFG_TICKLESS=1 KW_CFG_CPU_HZ=12000000 KW_CFG_HANDLER_STACK_SIZE=1024)
  kern_test(kern_systimer_${cores} run_systimer.py kern_systimer_${cores})
endforeach()
kern_test(kern_systimer_2_cycles run_systimer.py kern_systimer_2 --schedule cycles)
kern_image(kern_systimer_tick systimer.c 1 DT_OVERLAYS systimer.overlay.dts
           CONFIG KW_CFG_TICK_FROM_SYSTIMER=1 KW_CFG_CPU_HZ=12000000 KW_CFG_HANDLER_STACK_SIZE=1024)
kern_test(kern_systimer_tick run_systimer.py kern_systimer_tick)
