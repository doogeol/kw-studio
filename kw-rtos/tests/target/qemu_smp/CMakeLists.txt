# Test firmware for the 16 Cortex-M3 cores of machine kw-emu-m3, which a patch adds to QEMU (third_party/qemu-kw-emu-m3).
# The images are always built; a run without that QEMU is skipped. Runner: tests/emu/qemu/run_qemu_smp.py.
# 패치로 QEMU에 추가하는 kw-emu-m3 머신의 Cortex-M3 코어 16개용 테스트 펌웨어다(third_party/qemu-kw-emu-m3). 이미지는 항상
# 빌드하고 해당 QEMU가 없으면 실행을 건너뛴다. 실행기는 tests/emu/qemu/run_qemu_smp.py다.
set(components kernel work arch arch_kernel arch_common soc boot libc crc)
set(kernel_tests ${CMAKE_CURRENT_SOURCE_DIR}/../kernel)
# As in ../kernel, but with time slices of a millisecond: in mode=mt a tick comes by the clock of the host.
# ../kernel과 같지만 시간 할당량은 1밀리초다. mode=mt에서는 틱이 호스트 시계를 따라 발생한다.
set(small KW_CFG_PRIO_LEVELS=16 KW_CFG_HANDLER_STACK_SIZE=512 KW_CFG_TIME_SLICE_TICKS=1)

# smp_image(<name> <source> [<macro>[=<value>]...] [CONFIG <option>...])
function(smp_image name source)
  cmake_parse_arguments(A "" "" "CONFIG" ${ARGN})
  kw_add_image(${name} COMPONENTS ${components} SOURCES ${source} CONFIG ${small} ${A_CONFIG})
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
  set_tests_properties(qemu.smp_${name} PROPERTIES LABELS qemu TIMEOUT 1800 SKIP_RETURN_CODE 77 RUN_SERIAL ON
                       RESOURCE_LOCK kw_qemu)
endfunction()

# What a firmware finds at its start.
# 펌웨어 시작 시의 상태를 확인한다.
smp_image(smp_boot ${kernel_tests}/boot.c)
smp_test(boot_icount smp_boot mode=icount shift=0,3,5 expect=cores:16,info_ok:1,online:0)
smp_test(boot_mt smp_boot mode=mt repeat=20 expect=cores:16,info_ok:1,online:0)

# app.c waits at stage 2 for a device to raise a line, and this machine has none: what comes before, threads, calls between
# the cores and work queues, has to be good, and the rest of the program is the business of scripts/kwemu.
# app.c는 2단계에서 장치가 인터럽트 라인을 올리기를 기다리는데 이 머신에는 그런 장치가 없다. 그 앞의 스레드, 코어 간 호출, 작업
# 큐까지 통과해야 하고 나머지는 scripts/kwemu에서 시험한다.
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
  smp_image(smp_app_${lower} ${kernel_tests}/app.c CONFIG KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
  smp_test(app_${lower}_icount smp_app_${lower} mode=icount shift=2,3 seconds=10 expect=started:0xffff,stage:2)
  smp_test(app_${lower}_mt smp_app_${lower} mode=mt repeat=2 seconds=10 expect=started:0xffff,stage:2)
endforeach()
# The same with a chip that keeps the request until its handler takes it back.
# 핸들러가 거둘 때까지 칩이 요청을 유지하는 경우다.
smp_image(smp_stress_ack stress.c KW_SOC_EMU_IPI_ACK)
smp_test(stress_ack_mt smp_stress_ack mode=mt ack=yes limit=300)

# Would the test see a lock that does not lock?
# 잠금이 동작하지 않으면 테스트가 알아채는지 확인한다.
smp_image(smp_stress_no_lock stress.c NO_LOCK)
smp_test(planted_no_lock smp_stress_no_lock mode=mt exit=bad)
add_test(NAME qemu.smp_planted
  COMMAND ${KW_PYTHON} -B ${KW_ROOT}/tests/emu/qemu/planted_smp.py ${CMAKE_BINARY_DIR} ${CMAKE_C_COMPILER})
set_tests_properties(qemu.smp_planted PROPERTIES LABELS qemu TIMEOUT 1800 SKIP_RETURN_CODE 77 RUN_SERIAL ON RESOURCE_LOCK kw_qemu)

# The sample has no end: it is stopped when it has run a while.
# 예제는 끝이 없으므로 얼마간 실행한 뒤 멈춘다.
set_property(GLOBAL APPEND PROPERTY KW_QEMU_IMAGES smp_demo)
smp_test(demo_mt smp_demo mode=mt seconds=30 "text=smp_demo|sample 0|sample 100|sample 200" expect=samples_received:>199)
smp_test(demo_icount smp_demo mode=icount seconds=60 "text=smp_demo|sample 0|sample 100" expect=samples_received:>99,work_done[*]:+)

add_custom_target(check-qemu
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -L "^qemu$" --no-tests=error --output-on-failure
  USES_TERMINAL VERBATIM)
get_property(images GLOBAL PROPERTY KW_QEMU_IMAGES)
add_dependencies(check-qemu ${images})
