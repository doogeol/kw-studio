# The loader on the whole kernel, with one device whose driver a module brings. c01t and c04t: work and timers without a tick.
# 커널 전체에서 모듈이 드라이버를 제공하는 장치 하나로 로더를 시험한다. c01t와 c04t는 틱 없이 작업과 타이머를 실행한다.
kw_add_host_test(module SOURCES test_module.c VARIANTS c01 c02 c04 c01t c04t c01-up c04-swlock
  COMPONENTS ${KW_TEST_COMPONENTS} DTS full DT_OVERLAYS ${CMAKE_CURRENT_SOURCE_DIR}/module.overlay.dts DT_MODULES moddev
  CONFIG KW_CFG_DRIVER_MODULES=1)

# kw_malloc() of modules, and modules whose memory comes from the system heap, with both engines of the heap.
# 두 힙 구현에서 모듈의 kw_malloc()과 시스템 힙에서 메모리를 얻는 모듈을 검사한다.
foreach(kw_tlsf 0 1)
  kw_add_host_test(module_heap_${kw_tlsf} SOURCES test_module_heap.c VARIANTS c01 c04 c04-swlock
    COMPONENTS ${KW_TEST_COMPONENTS} CONFIG KW_CFG_SYS_HEAP=1 KW_CFG_HEAP_TLSF=${kw_tlsf} KW_CFG_DRIVER_MODEL=0)
endforeach()

# Modules and triggers, with the soft stage. The lines are those of the tests of the triggers.
# 소프트 단계가 있는 모듈과 트리거를 시험한다. 트리거 테스트와 같은 라인을 쓴다.
set(kw_trig COMPONENTS kernel work trig module crc arch arch_kernel arch_common soc WITHOUT KW_CFG_FS KW_CFG_SHELL DTS full
  DT_OVERLAYS ${KW_ROOT}/tests/kernel/trig_soft.overlay.dts ${KW_ROOT}/tests/kernel/trig_source.overlay.dts
  DEFINES KW_TRIG_SEAM_OWNER CONFIG KW_CFG_TRIG=1 KW_CFG_TRIG_SOFT=1)
kw_add_host_test(module_trig SOURCES test_module_trig.c VARIANTS c01 c02 c04 c01-up c04-swlock ${kw_trig})

# The loader alone, with every option, and stand-ins for all that it calls: the file of the commands for files and shell and
# the driver core are taken out of the set.
# 모든 옵션을 켠 로더만 두고 호출 대상은 모두 대체한다. 파일과 셸 관련 명령 파일 및 드라이버 코어를 목록에서 뺀다.
kw_add_host_test(module_order SOURCES test_order.c VARIANTS c01 COMPONENTS module crc littlefs
  CONFIG KW_CFG_DRIVER_MODULES=1 KW_CFG_SUPERVISE=1 KW_CFG_LOG_LEVEL=1 KW_CFG_TRIG=1)
get_target_property(kw_files host_module_order_c01.normal SOURCES)
list(FILTER kw_files EXCLUDE REGEX "/kw_module_shell[.]c$|/drivers/")
set_property(TARGET host_module_order_c01.normal PROPERTY SOURCES ${kw_files})

# Random files through the loader alone and through a model of it, with the address and undefined behaviour checks of the
# compiler where it has them.
# 무작위 파일을 로더 단독 구성과 로더 모델에 넣어 본다. 컴파일러에서 지원하면 주소 및 정의되지 않은 동작 검사를 켠다.
include(CheckCSourceCompiles)
set(kw_sanitize -fsanitize=address,undefined -fno-sanitize-recover=undefined)
set(CMAKE_REQUIRED_FLAGS "-fsanitize=address,undefined")
check_c_source_compiles("int main(void) { return 0; }" KW_HOST_HAS_SANITIZERS)
unset(CMAKE_REQUIRED_FLAGS)
if(NOT KW_HOST_HAS_SANITIZERS)
  set(kw_sanitize)
endif()
# The triggers once more with these checks.
# 이 검사를 켜고 트리거를 한 번 더 시험한다.
if(KW_HOST_HAS_SANITIZERS)
  kw_add_host_test(module_trig_asan SOURCES test_module_trig.c VARIANTS c01 c04 ${kw_trig} KW_CFG_LOCK_DEBUG=1)
  foreach(kw_variant c01 c04)
    get_property(kw_TARGETS GLOBAL PROPERTY KW_SET_host_module_trig_asan_${kw_variant}_TARGETS)
    foreach(kw_target t_module_trig_asan_${kw_variant} ${kw_TARGETS})
      target_compile_options(${kw_target} PRIVATE ${kw_sanitize})
    endforeach()
    target_link_options(t_module_trig_asan_${kw_variant} PRIVATE ${kw_sanitize})
  endforeach()
endif()
# KW_CFG_LOCK_STATS: the stand-ins of loader_stubs.h define the locks, which are not in place then.
# KW_CFG_LOCK_STATS를 켜면 loader_stubs.h의 대체 구현이 정의하는 잠금이 그 위치에 없다.
kw_add_objects(host_module_fuzz COMPONENTS module crc DTS none
  CONFIG KW_CFG_MODULES=1 KW_CFG_NUM_CORES=1 KW_CFG_LOCK_STATS=1 KW_CFG_FS=0 KW_CFG_SHELL=0 KW_CFG_WORKQ=0 KW_CFG_DRIVER_MODEL=0)
foreach(kw_key OBJECTS TARGETS FLAGS INCLUDES)
  get_property(kw_${kw_key} GLOBAL PROPERTY KW_SET_host_module_fuzz_${kw_key})
endforeach()
add_executable(t_module_fuzz fuzz_harness.c ${kw_OBJECTS})
target_include_directories(t_module_fuzz PRIVATE ${kw_INCLUDES})
target_compile_options(t_module_fuzz PRIVATE ${kw_FLAGS})
target_link_options(t_module_fuzz PRIVATE ${KW_CPU_FLAGS} ${KW_USER_FLAGS} ${kw_sanitize})
foreach(kw_target t_module_fuzz ${kw_TARGETS})
  target_compile_options(${kw_target} PRIVATE ${kw_sanitize})
endforeach()
set_property(GLOBAL APPEND PROPERTY KW_HOST_TESTS t_module_fuzz)
add_test(NAME module.fuzz COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_fuzz.py --harness $<TARGET_FILE:t_module_fuzz>)
set_tests_properties(module.fuzz PROPERTIES LABELS area-module TIMEOUT 2400)

# scripts/kwmod.py. Part of target check-tools; without arm-none-eabi-gcc only the RISC-V and file cases run.
# scripts/kwmod.py는 check-tools 타깃에서 검사한다. arm-none-eabi-gcc가 없으면 RISC-V와 파일 사례만 실행한다.
add_test(NAME module.tool COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/test_kwmod.py)
set_tests_properties(module.tool PROPERTIES LABELS tool TIMEOUT 1800)      # a minute; far more on a busy machine
    # 1분 정도 걸리며 부하가 큰 장비에서는 훨씬 오래 걸린다
