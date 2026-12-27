# The simulator's own validation suite. Two workers at most: it also measures time.
# 시뮬레이터 자체 검증 모음이다. 시간도 측정하므로 작업자는 최대 두 개로 제한한다.
add_test(NAME emu.self COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/run_all.py --quick -j 2
         --out ${CMAKE_BINARY_DIR}/emu-self)
set_tests_properties(emu.self PROPERTIES LABELS emu-self TIMEOUT 1200 RESOURCE_LOCK kw_host PROCESSORS 2)

# The driver core and a driver as Cortex-M0 code on the simulator, with the C models of tests/models as the hardware.
# tests/models의 C 모델을 하드웨어로 삼아 시뮬레이터에서 드라이버 코어와 드라이버 하나를 Cortex-M0 코드로 실행한다.
add_test(NAME emu.drv_core COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_drv_m0.py --out ${CMAKE_BINARY_DIR}/emu-drv)
set_tests_properties(emu.drv_core PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# The driver of the DMA-330 in the same way: the programs that it writes for the controller, and its cycles.
# 같은 방식으로 DMA-330 드라이버가 컨트롤러용으로 작성한 프로그램과 사이클 수를 검사한다.
add_test(NAME emu.dma_pl330 COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_dma_pl330_m0.py
         --out ${CMAKE_BINARY_DIR}/emu-dma-pl330)
set_tests_properties(emu.dma_pl330 PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# The host of these models: linked models, models without registers.
# 이 모델의 호스트다. 서로 연결된 모델과 레지스터 없는 모델을 다룬다.
add_test(NAME emu.kwsim COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_kwsim.py)
set_tests_properties(emu.kwsim PROPERTIES LABELS emu TIMEOUT 120 SKIP_RETURN_CODE 77)

# The RISC-V port, for which there is no simulator: its C files in the front end of clang, its assembly text interpreted.
# 시뮬레이터가 없는 RISC-V 포트는 C 파일을 clang 프런트엔드로 검사하고 어셈블리 텍스트를 해석한다.
add_test(NAME emu.riscv COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_riscv.py)
set_tests_properties(emu.riscv PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)

# memcpy(), memmove() and memset() against a reference, as code of both CPUs with its cycles and as code of the host.
# 두 CPU의 코드와 호스트 코드로 memcpy(), memmove(), memset()을 참조 구현과 비교한다. 두 CPU의 사이클 수도 잰다.
foreach(kind m3 m0 host)
  add_test(NAME emu.string_${kind} COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_string.py --on ${kind}
           --out ${CMAKE_BINARY_DIR}/emu-string-${kind})
  set_tests_properties(emu.string_${kind} PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endforeach()
set_tests_properties(emu.string_m3 emu.string_m0 PROPERTIES LABELS emu)
set_tests_properties(emu.string_host PROPERTIES LABELS tool)

# The formatter of the shell and of printf() as Cortex-M3 and Cortex-M0 code: texts, cycles, stack, size.
# 셸과 printf()의 포매터를 Cortex-M3와 Cortex-M0 코드로 실행해 텍스트, 사이클 수, 스택, 크기를 검사한다.
add_test(NAME emu.fmt COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_fmt_m0.py --out ${CMAKE_BINARY_DIR}/emu-fmt)
set_tests_properties(emu.fmt PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# kw_printf() and kw_snprintf() as Cortex-M3 and Cortex-M0 code: texts, cycles, stack, size.
# kw_printf()와 kw_snprintf()를 Cortex-M3와 Cortex-M0 코드로 실행해 텍스트, 사이클 수, 스택, 크기를 검사한다.
add_test(NAME emu.print COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_print.py --out ${CMAKE_BINARY_DIR}/emu-print)
set_tests_properties(emu.print PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# strtol() and its like, the string functions without a test of their own and the heap of a program as code of both CPUs.
# strtol() 계열, 별도 테스트가 없는 문자열 함수, 프로그램 힙을 두 CPU의 코드로 실행한다.
add_test(NAME emu.libc COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_libc_m0.py --out ${CMAKE_BINARY_DIR}/emu-libc)
set_tests_properties(emu.libc PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# The follower that counts jumps, locks and reads for the budgets of tests/emu/paths, on code whose answers are known; and the
# page made from its measurements against the budgets.
# tests/emu/paths의 한도와 비교할 점프, 잠금, 읽기 횟수를 세는 추적기를 정답을 아는 코드로 검사한다. 측정값으로 만든 페이지도
# 한도와 대조한다.
add_test(NAME emu.tracer COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/paths/test_tracer.py)
set_tests_properties(emu.tracer PROPERTIES LABELS emu TIMEOUT 120 SKIP_RETURN_CODE 77)
add_test(NAME tool.doc_paths COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/paths/test_paths.py --doc
         ${KW_ROOT}/doc/generated/paths.md --check)
set_tests_properties(tool.doc_paths PROPERTIES LABELS tool TIMEOUT 60)

# The follower that gives each exception its handler stack, on made-up traces.
# 예외별로 핸들러 스택을 구분하는 추적기를 가상 실행 기록으로 검사한다.
add_test(NAME emu.follower COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/kernel/test_follower.py)
set_tests_properties(emu.follower PROPERTIES LABELS emu TIMEOUT 60)

# The heap of the kernel with both engines as Cortex-M3 and Cortex-M0 code: clocks with interrupts masked, bytes.
# 두 구현의 커널 힙을 Cortex-M3와 Cortex-M0 코드로 실행해 인터럽트를 마스킹한 동안의 클록 수와 바이트 수를 잰다.
add_test(NAME emu.heap COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_heap_cycles.py --out ${CMAKE_BINARY_DIR}/emu-heap)
set_tests_properties(emu.heap PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)

# The cache operations of a Cortex-M7 against a model of its data cache, and the order of kw_arch_reset().
# Cortex-M7의 캐시 연산을 데이터 캐시 모델과 비교하고 kw_arch_reset()의 순서를 검사한다.
add_test(NAME emu.arm_cache COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_arm_cache.py
         --out ${CMAKE_BINARY_DIR}/emu-arm-cache)
set_tests_properties(emu.arm_cache PROPERTIES LABELS emu TIMEOUT 120 SKIP_RETURN_CODE 77)

# Calls of a module into a firmware through literals, as code of both CPUs in code RAM and in data RAM, with their cycles.
# 모듈에서 리터럴을 통해 펌웨어를 호출한다. 두 CPU에서 코드 RAM과 데이터 RAM에 코드를 두고 사이클 수도 측정한다.
add_test(NAME emu.module_calls COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_module_calls_m0.py
         --out ${CMAKE_BINARY_DIR}/emu-module-calls)
set_tests_properties(emu.module_calls PROPERTIES LABELS emu TIMEOUT 300 SKIP_RETURN_CODE 77)

# The loader (subsys/module) as Cortex-M0 and as Cortex-M3 code: modules that are built once run in firmwares that differ, or are
# refused for the right reason; planted defects. The time is for a busy machine, a run takes ten seconds.
# 로더(subsys/module)를 Cortex-M0와 Cortex-M3 코드로 검사한다. 한 번 빌드한 모듈이 서로 다른 펌웨어에서 실행되거나 올바른 이유로
# 거부되는지, 심어 둔 결함을 잡는지 본다. 제한 시간은 바쁜 머신을 고려한 값이며 한 번 실행에 10초가 걸린다.
foreach(kind m0 m3)
  add_test(NAME module.emu_${kind} COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_modules_m0.py --cpu cortex-${kind}
           --out ${CMAKE_BINARY_DIR}/emu-modules-${kind})
  set_tests_properties(module.emu_${kind} PROPERTIES LABELS emu TIMEOUT 1800 SKIP_RETURN_CODE 77)
endforeach()

# The instruction and exception cases of v7m/ on QEMU: a second opinion on every expected value. QEMU is optional.
# v7m/의 명령과 예외 사례를 QEMU에서도 실행해 모든 기댓값을 교차 검증한다. QEMU는 선택 사항이다.
find_program(KW_QEMU_ARM qemu-system-arm)
mark_as_advanced(KW_QEMU_ARM)
if(KW_QEMU_ARM)
  add_test(NAME emu.v7m_on_qemu COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/qemu/oracle.py --out ${CMAKE_BINARY_DIR}/emu-v7m-qemu)
  set_tests_properties(emu.v7m_on_qemu PROPERTIES LABELS qemu TIMEOUT 1200 SKIP_RETURN_CODE 77 RESOURCE_LOCK kw_qemu)
endif()

# The Cortex-M3 of the simulator against the architecture manual and the host; without --quick it takes two minutes.
# 시뮬레이터의 Cortex-M3를 아키텍처 매뉴얼 및 호스트와 대조한다. --quick이 없으면 2분 걸린다.
add_test(NAME emu.v7m COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/v7m/run.py --quick --out ${CMAKE_BINARY_DIR}/emu-v7m)
set_tests_properties(emu.v7m PROPERTIES LABELS emu TIMEOUT 600 SKIP_RETURN_CODE 77)
