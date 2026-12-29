# Test firmware for the 16 Cortex-M3 cores of machine kw-emu-m3, which a patch adds to QEMU (third_party/qemu-kw-emu-m3).
# The runner prepares QEMU on demand. Runner: tests/emu/qemu/run_qemu_smp.py.
# 패치로 QEMU에 추가하는 kw-emu-m3 머신의 Cortex-M3 코어 16개용 테스트 펌웨어다(third_party/qemu-kw-emu-m3). 실행할 때
# 필요한 QEMU를 빌드한다. 실행기는 tests/emu/qemu/run_qemu_smp.py다.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
set(kernel_tests ${CMAKE_CURRENT_SOURCE_DIR}/../kernel)
# Exercise the kernel's default slice and placement policy.
# 커널의 기본 시간 할당량과 코어 배치 정책을 시험한다.
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_HANDLER_STACK_SIZE=512)

# smp_image(<name> <source> [<macro>[=<value>]...] [CONFIG <option>...])
function(smp_image name source)
  cmake_parse_arguments(A "" "" "CONFIG;DT_OVERLAYS" ${ARGN})
  kw_add_image(${name} COMPONENTS ${components} SOURCES ${source} CONFIG ${small} ${A_CONFIG} DT_OVERLAYS ${A_DT_OVERLAYS})
  get_property(targets GLOBAL PROPERTY KW_SET_${name}_TARGETS)
  foreach(target ${targets})
    target_compile_definitions(${target} PRIVATE ${A_UNPARSED_ARGUMENTS})
  endforeach()
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES ${name})
endfunction()

# smp_test(<name> <image> [<argument of run_qemu_smp.py>...]): one at a time, 16 threads of the host are busy.
# smp_test(<이름> <이미지> [<run_qemu_smp.py 인수>...]): 호스트 스레드 16개를 쓰므로 한 번에 하나씩 실행한다.
function(smp_test name image)
  add_test(NAME qemu.smp_${name}
    COMMAND ${CMAKE_COMMAND} -E env KW_ARM_GCC=${CMAKE_C_COMPILER}
            ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/run_qemu_smp.py $<TARGET_FILE:${image}.elf> ${ARGN})
  set_tests_properties(qemu.smp_${name} PROPERTIES LABELS qemu TIMEOUT 1800 RUN_SERIAL ON
                       RESOURCE_LOCK kw_qemu)
endfunction()

# The two priority levels must be exercised on one NVIC, with the real SMP kernel and a running virtual clock.
# 실제 SMP 커널과 가상 시계를 사용해 한 NVIC에서 두 우선순위를 검사한다.
if(EXISTS "${KW_ROOT}/tests/port/CMakeLists.txt" AND NOT "port_conf" IN_LIST KW_BOARD_SKIP_IMAGES)
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES port_conf)
  smp_test(port_conf port_conf mode=icount shift=3,4 seconds=45 limit=60
           "text=pass,0,\"time.busy_wait\"|pass,0,\"irq.mask\"|pass,0,\"irq.nest\"|pass,0,\"irq.enable\"|pass,0,\"smp.ipi\"|$KT,end,3,")
endif()

smp_image(smp_bench bench.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_image(smp_bench_legacy bench.c CONFIG KW_CFG_DRIVER_MODEL=0 DT_OVERLAYS legacy.overlay.dts)
foreach(image smp_bench smp_bench_legacy)
  target_link_options(${image}.elf PRIVATE "LINKER:--wrap=kw_sched_swap" "LINKER:--wrap=kw_ipi_isr")
endforeach()
smp_test(bench smp_bench mode=icount shift=3 limit=30
         expect=call_ipis:256,call_swaps:0,work_ipis:256,work_swaps:0,wake_ipis:256,wake_cycles:>0,total_cycles:>0)
smp_test(bench_legacy smp_bench_legacy mode=icount shift=3 limit=30
         expect=call_ipis:256,call_swaps:>0,work_ipis:256,work_swaps:>0,wake_ipis:256,wake_cycles:>0,total_cycles:>0)

if(TARGET vsync)
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES vsync)
  smp_test(vsync vsync mode=icount shift=3,4 limit=30
           "expect=edges[0]:12,edges[1]:50,handled[0]:12,handled[1]:50,merged[*]:0,repeated:0,swaps:12,grants:11,max_us[*]:<500")
  # Parallel hosts can miss a frame. Keep the swap and repeat counts together with the IRQ accounting.
  # 병렬 실행에서 이전 화면을 다시 표시한 횟수와 교체 횟수를 IRQ 집계와 함께 남긴다.
  string(CONCAT frame_counts "expect=edges[0]:12,edges[1]:50,handled[*]:>0,merged[0]:<12,"
    "swaps:>0,repeated:<12,grants:<12,max_us[*]:>-1")
  smp_test(vsync_mt vsync mode=mt repeat=3 limit=30 "${frame_counts},merged[1]:<50")
  set(vsync_dir ${KW_ROOT}/samples/vsync)
  kw_add_image(smp_vsync_late COMPONENTS ${components} fmt SOURCES ${vsync_dir}/main.c
    CONFIG KW_CFG_DRIVER_MODEL=0 DT_OVERLAYS ${vsync_dir}/frames.overlay.dts)
  get_property(vsync_targets GLOBAL PROPERTY KW_SET_smp_vsync_late_TARGETS)
  foreach(t ${vsync_targets})
    target_compile_definitions(${t} PRIVATE FRAME_STALL=1)
  endforeach()
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES smp_vsync_late)
  smp_test(vsync_late smp_vsync_late mode=icount shift=3,4 limit=30
           "expect=edges[0]:12,edges[1]:50,handled[0]:12,merged[0]:0,merged[1]:>1,repeated:1,swaps:11,grants:10,latched:1,max_us[1]:>8000")
  smp_test(vsync_late_mt smp_vsync_late mode=mt repeat=3 limit=30
           "${frame_counts},merged[1]:>1,latched:1")
endif()

if(TARGET vblank AND TARGET vblank_cpu)
  set(vsync_dir ${KW_ROOT}/samples/vsync)
  foreach(image smp_vblank_stream smp_vblank_recover)
    kw_add_image(${image} COMPONENTS ${components} trig fmt SOURCES ${vsync_dir}/vblank.c
      CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_TRIG=1 KW_CFG_HANDLER_STACK_SIZE=1024
      DT_OVERLAYS ${vsync_dir}/frames.overlay.dts ${vsync_dir}/vblank.overlay.dts)
    get_property(stream_targets GLOBAL PROPERTY KW_SET_${image}_TARGETS)
    foreach(t ${stream_targets})
      target_compile_definitions(${t} PRIVATE VBLANK_QUEUE=2)
      if(image STREQUAL "smp_vblank_recover")
        target_compile_definitions(${t} PRIVATE VBLANK_RECOVERY=1)
      endif()
    endforeach()
    set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES ${image})
  endforeach()
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES vblank vblank_cpu)
  # 120/240 Hz at 5% and 10%, then three rejected transactions at 240 Hz, 5%.
  # 마지막 240 Hz, 5% 시험에서는 세 설정을 고의로 실패시켜 기존 화면 유지를 검사한다.
  string(CONCAT windows "expect=profiles_done:5,budget_ns[0]:416666,budget_ns[1]:833333,"
    "budget_ns[2]:208333,budget_ns[3]:416666,budget_ns[4]:208333,inspected[*]:>0,"
    "captures[0]:50,captures[1]:50,captures[2]:25,captures[3]:25,captures[4]:25")
  string(CONCAT ontime "${windows},applied[0]:24,applied[1]:24,applied[2]:24,applied[3]:24,"
    "applied[4]:21,held[4]:3,late[4]:2,invalid[4]:1,max_ns[*]:<208333,margin_ns[*]:>0")
  set(queued "${ontime},margin_ns[4]:5,coalesced[*]:>0,irq_us[*]:>4000")
  smp_test(vblank vblank mode=icount shift=3,4,6 limit=120 "${queued}")
  smp_test(vblank_mt vblank mode=mt repeat=5 limit=60 "${queued}")
  smp_test(vblank_stream smp_vblank_stream mode=icount shift=3,4,6 limit=120 "${queued},streamed[*]:22")
  # Five masked edges, two preloaded commands. Reject a late retry, skip
  # the other two expired commands and refill across multiple ring wraps.
  # 다섯 번째 경계까지 IRQ를 막는다. 늦은 재시도 한 번을 거부하고 나머지 두 건을 건너뛴다.
  string(CONCAT recovery "expect=profiles_done:4,budget_ns[0]:416666,budget_ns[1]:833333,"
    "budget_ns[2]:208333,budget_ns[3]:416666,inspected[*]:>0,invalid[*]:0,max_ns[*]:8000,"
    "captures[0]:200,captures[1]:200,captures[2]:100,captures[3]:100")
  smp_test(vblank_recover smp_vblank_recover mode=icount shift=3,4,6 limit=120
    "${recovery},applied[*]:93,held[*]:3,late[*]:1,skipped[*]:2,streamed[*]:92")
  smp_test(vblank_recover_mt smp_vblank_recover mode=mt repeat=3 limit=60
    "${recovery},applied[*]:>1,held[*]:>2,late[*]:>0,skipped[*]:>1,streamed[*]:>0")
  smp_test(vblank_cpu vblank_cpu mode=icount shift=3,4,6 limit=120 "${ontime},coalesced[*]:0")
  # Host scheduling can exceed the shortest window. Record every miss, and check
  # that even a late IRQ cannot expose a partial bank or change the next frame.
  # 호스트 지연이 짧은 구간을 넘을 수 있다. 미반영 횟수와 부분 반영 방지를 확인한다.
  smp_test(vblank_cpu_mt vblank_cpu mode=mt repeat=5 limit=60
    "${windows},applied[*]:>-1,held[*]:>-1,late[*]:>-1,coalesced[*]:>-1,irq_us[*]:>-1,max_ns[*]:<833333")
endif()

smp_image(smp_urgent urgent.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(urgent_icount smp_urgent mode=icount shift=0,3,4 repeat=3 limit=20
         expect=phase:5,irq:1,remote:1,ticks:2,elapsed_us:<2001,grants:5,missed:0)
smp_test(urgent_mt smp_urgent mode=mt repeat=8 limit=20
         expect=phase:5,irq:1,remote:1,grants:<7,missed:<6,missed_us:>-1,missed_ticks:<3)
smp_image(smp_urgent_stall urgent.c STALL_DISPATCH=1 CONFIG KW_CFG_DRIVER_MODEL=0)
target_link_options(smp_urgent_stall.elf PRIVATE "LINKER:--wrap=kw_sched_swap")
smp_test(urgent_stall smp_urgent_stall mode=icount shift=0,3,4 limit=20
         expect=phase:5,irq:1,remote:1,grants:6,missed:3,missed_us:>2149,missed_ticks:0,ticks:2,elapsed_us:<2001)
smp_image(smp_urgent_noslice urgent.c CONFIG KW_CFG_DRIVER_MODEL=0 KW_CFG_SMP_AUTO_MIGRATE=1 KW_CFG_TIME_SLICE_TICKS=0 KW_CFG_TICK_HZ=2000)
smp_test(urgent_noslice smp_urgent_noslice mode=icount shift=0,3 limit=20
         expect=phase:5,irq:1,remote:1,ticks:4,elapsed_us:<2001,grants:5,missed:0)

smp_image(smp_policy policy.c CONFIG KW_CFG_DRIVER_MODEL=0)
# High shifts force ticks to become pending during PendSV with all 16 CPUs busy.
# shift가 높으면 16개 코어가 함께 실행되면서 PendSV 도중에 틱이 대기한다.
smp_test(policy_icount smp_policy mode=icount shift=0,3,4,6,7 repeat=2 limit=20 "expect=load[*]:2,stable:32,moved:1,slice_us:1000,tick_cycles:150000,first_turn:1")
smp_test(policy_mt smp_policy mode=mt repeat=5 limit=20 "expect=load[*]:2,stable:32,moved:1,slice_us:1000,tick_cycles:150000,first_turn:1")

# Four sample blocks in A-B-B-A order. Limit p99 in virtual time only.
# A-B-B-A 네 구간으로 측정한다. p99 상한은 명령 수 기반 가상 시간에서만 적용한다.
smp_image(smp_cost cost.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_image(smp_fan fan.c CONFIG KW_CFG_DRIVER_MODEL=0)
set(cost_counts "expect=count:1024,delivered:512,stale:0,full:0,expired:0")
set(fan_counts "expect=total:3840,unblocked[*]:960,full:0,stale:0,expired:0,signals[*]:+")
smp_test(cost smp_cost mode=icount shift=3 limit=40 abba=samples:sem:packet:100 ${cost_counts})
smp_test(fan smp_fan mode=icount shift=3 limit=40 abba=times:central:direct:1000 ${fan_counts})
smp_test(cost_mt smp_cost mode=mt repeat=3 limit=40 abba=samples:sem:packet ${cost_counts})
smp_test(fan_mt smp_fan mode=mt repeat=3 limit=40 abba=times:central:direct ${fan_counts})

smp_image(smp_deadline deadline.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(deadline smp_deadline mode=icount shift=0,3,4 repeat=3 limit=20
         "expect=before[*]:0,expired[*]:0,delivered:22,stale:0,submitted:22,mask_us[*]:<100,age_us[*]:<400")

foreach(fault deadline atomic)
  add_test(NAME qemu.smp_planted_${fault}
    COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/planted_smp.py ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER} ${fault})
  set_tests_properties(qemu.smp_planted_${fault} PROPERTIES LABELS qemu TIMEOUT 1800 RUN_SERIAL ON RESOURCE_LOCK kw_qemu)
endforeach()

smp_image(smp_pressure pressure.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(pressure_icount smp_pressure mode=icount shift=0,3 limit=20 expect=progress:8,accepted:>127,stale:>127,full:>0)
smp_test(pressure_mt smp_pressure mode=mt repeat=3 limit=20 expect=progress:8,accepted:>127,stale:>127)

smp_image(smp_slots slots.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(slots_mt smp_slots mode=mt repeat=4 limit=20 expect=delivered:65,stale:128,done:64)
smp_test(slots_icount smp_slots mode=icount shift=0,3 limit=20 expect=delivered:65,stale:128,done:64)

smp_image(smp_wake wake.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(wake_mt smp_wake mode=mt repeat=5 limit=20 expect=accepted:498,delivered:16,stale:482,served:13)
smp_test(wake_icount smp_wake mode=icount shift=0,3 limit=20 expect=accepted:498,delivered:16,stale:482,served:13)

smp_image(smp_routes routes.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(routes_mt smp_routes mode=mt repeat=4 expect=pairs:240 limit=20)
smp_test(routes_icount smp_routes mode=icount shift=0,3 expect=pairs:240 limit=20)

smp_image(smp_mailbox mailbox.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(mailbox smp_mailbox mode=icount shift=3 limit=10)
smp_test(mailbox_mt smp_mailbox mode=mt repeat=3 limit=10)

smp_image(smp_irq irq.c CONFIG KW_CFG_DRIVER_MODEL=0)
smp_test(irq_icount smp_irq mode=icount shift=0,3 expect=served:0xffff)
smp_test(irq_mt smp_irq mode=mt repeat=5 expect=served:0xffff)

if(TARGET native_mod)
  set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES native_mod)
  smp_test(irq_shell native_mod mode=mt seconds=10 command=irqs
           "text=kw> irqs|Global tick CPU 1, console IRQ 0, IPI 224-239|Connected console IRQ 0 on CPU 0|CPU  IPI  ASSIGNED DEVICE IRQs (including unused lines)|0  224  0 16|15  239  15 31|207 223|REQ MERGED PEAK FULL STALE QUEUED WOKEN CALLS IPI_ASSERT|kw> " expect=kw_irq_spurious:0)
endif()

# What a firmware finds at its start.
# 펌웨어 시작 시의 상태를 확인한다.
smp_image(smp_boot ${kernel_tests}/boot.c)
smp_test(boot_icount smp_boot mode=icount shift=0,3,5 expect=cores:16,info_ok:1,online:0)
smp_test(boot_mt smp_boot mode=mt repeat=20 expect=cores:16,info_ok:1,online:0)

# Inject the missing device IRQ from each CPU, then test fault recovery using an undefined instruction.
# 각 코어에서 비어 있는 장치 IRQ를 요청한 다음 미정의 명령으로 폴트 복구를 확인한다.
# ../kernel/ipi.c is not here: it judges the answer of another core by a number of loops, which says nothing when the host
# decides how long that core stands still. The stress image has calls and wake-ups between the cores without a limit.
# ../kernel/ipi.c는 넣지 않았다. 이 프로그램은 다른 코어의 응답을 루프 횟수로 판정하는데, 호스트가 코어를 얼마나 멈춰 둘지 정하는
# 환경에서는 의미가 없다. 코어 간 호출과 깨우기는 시간 제한 없이 스트레스 이미지에서 시험한다.
foreach(backend SWLOCK SYNCLOCK NATIVE)
  string(TOLOWER ${backend} lower)
  smp_image(smp_stress_${lower} stress.c CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
  smp_test(stress_${lower}_mt smp_stress_${lower} mode=mt repeat=3 limit=300)
  smp_image(smp_stress_short_${lower} stress.c ROUNDS=600u CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
  smp_test(stress_${lower}_icount smp_stress_short_${lower} mode=icount shift=0,1,2,3 limit=300)
  set(app_result "expect=started:0xffff,stage:3,lines_seen:48")
  set(selftest)
  if(backend STREQUAL "NATIVE")
    # Each secondary must complete the global exclusive-monitor test.
    # 보조 코어 15개가 모두 전역 배타 모니터 검사를 마쳐야 한다.
    set(selftest KW_CFG_ATOMIC_SELFTEST=1)
    string(APPEND app_result ",st_rounds:15,st_word:0,st_ready:0,st_done:0")
  endif()
  smp_image(smp_app_${lower} ${kernel_tests}/app.c TEST_SELF_PEND TEST_NO_BUS_ERRORS
            CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend} ${selftest})
  smp_test(app_${lower}_icount smp_app_${lower} mode=icount shift=2,3 limit=30 "${app_result}")
  smp_test(app_${lower}_mt smp_app_${lower} mode=mt repeat=2 limit=30 "${app_result}")
endforeach()
# The same with a chip that keeps the request until its handler takes it back.
# 핸들러가 거둘 때까지 칩이 요청을 유지하는 경우다.
smp_image(smp_migrate stress.c ROUNDS=600u CONFIG KW_CFG_SMP_AUTO_MIGRATE=1)
smp_test(migrate_icount smp_migrate mode=icount shift=0,3 limit=300)
smp_test(migrate_mt smp_migrate mode=mt limit=300)
smp_image(smp_stress_ack stress.c KW_SOC_EMU_IPI_ACK DT_OVERLAYS legacy.overlay.dts)
smp_test(stress_ack_mt smp_stress_ack mode=mt ack=yes limit=300)

# Would the test see a lock that does not lock?
# 잠금이 동작하지 않으면 테스트가 알아채는지 확인한다.
smp_image(smp_stress_no_lock stress.c NO_LOCK)
smp_test(planted_no_lock smp_stress_no_lock mode=mt exit=bad)
add_test(NAME qemu.smp_planted
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/planted_smp.py ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(qemu.smp_planted PROPERTIES LABELS qemu TIMEOUT 1800 RUN_SERIAL ON RESOURCE_LOCK kw_qemu)

# The sample has no end: it is stopped when it has run a while.
# 예제는 끝이 없으므로 얼마간 실행한 뒤 멈춘다.
set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES smp_demo)
smp_test(demo_mt smp_demo mode=mt seconds=30 "text=smp_demo|sample 0|sample 100|sample 200" expect=samples_received:>199)
smp_test(demo_icount smp_demo mode=icount seconds=60 "text=smp_demo|sample 0|sample 100" expect=samples_received:>99,work_done[*]:+)

add_custom_target(check-qemu
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwqemu_build.py
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L "^qemu$" --no-tests=error --output-on-failure
  USES_TERMINAL VERBATIM)
get_property(images GLOBAL PROPERTY KW_QEMU_IMAGES)
add_dependencies(check-qemu ${images})
