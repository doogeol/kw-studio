# Host tests. Every area is one executable per test variant; every executable runs through
# scripts/kwtest.py, one at a time on this machine, because its checks depend on timing.
# 호스트 테스트는 영역마다 테스트 변형별로 실행 파일 하나를 만든다. 시간에 의존하는 검사라 이 머신에서는 scripts/kwtest.py를 통해
# 한 번에 하나씩 실행한다.
#
# A variant is <name>:<cores>:<tickless>:<backend>. Test name <area>.<name>; labels area-<area>,
# cores-<nn>, tickless, backend-<name> (only the variants of KW_TEST_BACKEND_VARIANTS).
# 변형 형식은 <name>:<cores>:<tickless>:<backend>다. 테스트 이름은 <area>.<name>이고 레이블은 area-<area>, cores-<nn>, tickless,
# backend-<name>(KW_TEST_BACKEND_VARIANTS에 속하는 변형만)이다.
set(KW_TEST_VARIANTS
    c01:1:0:NATIVE c02:2:0:NATIVE c04:4:0:NATIVE c16:16:0:NATIVE c01t:1:1:NATIVE c04t:4:1:NATIVE c16t:16:1:NATIVE)
# The other ways to make an atomic operation: target check-backends.
# 다른 원자 연산 구현은 check-backends 타깃으로 검사한다.
set(KW_TEST_BACKEND_VARIANTS
    c01-up:1:0:UP c02-swlock:2:0:SWLOCK c03-swlock:3:0:SWLOCK c04-swlock:4:0:SWLOCK c16-swlock:16:0:SWLOCK
    c04t-swlock:4:1:SWLOCK c02-synclock:2:0:SYNCLOCK c04-synclock:4:0:SYNCLOCK)
set(KW_TEST_POOL ${KW_ROOT}/tests/harness/kw_test_pool.c)      # for areas that include kw_test_pool.h
                                                               # kw_test_pool.h를 포함하는 영역용이다.
# For areas without the component kernel: the calls that drivers use, on one host thread (kw_stub_kernel.h).
# kernel 컴포넌트가 없는 영역용이다. 드라이버가 쓰는 함수를 호스트 스레드 하나에서 실행한다(kw_stub_kernel.h).
set(KW_TEST_STUB_KERNEL ${KW_ROOT}/tests/harness/kw_stub_kernel.c)
set(KW_TEST_COMPONENTS kernel work fw fs littlefs module crc shell fmt err arch arch_kernel arch_common soc)
foreach(kw_name mline diag)                                    # as soon as their directories exist
                                                               # 해당 디렉터리가 생기는 즉시
  if(kw_name IN_LIST KW_FIRMWARE_COMPONENTS)
    list(APPEND KW_TEST_COMPONENTS ${kw_name})
  endif()
endforeach()
set(KW_TEST_LOCK "" CACHE FILEPATH "Lock file of the host tests; empty: one per user in the temporary directory")

# kw_add_host_test(<area> SOURCES <file>... [VARIANTS <name>...] [EXPECT FAIL|TIMEOUT]
#                  [COMPONENTS <component>... [NO_HARNESS] [DEFINES <macro>[=<value>]...]
#                  [WITHOUT <option>...] [<arguments of kw_add_objects>]])
# 호스트 테스트를 추가하는 형식은 kw_add_host_test(<area> SOURCES <file>... [VARIANTS <name>...] [EXPECT FAIL|TIMEOUT] [COMPONENTS
# <component>... [NO_HARNESS] [DEFINES <macro>[=<value>]...] [WITHOUT <option>...] [<kw_add_objects의 인자>]])다.
#
# Without COMPONENTS the area is linked with the shared sets host_<variant> (KW_TEST_COMPONENTS), which are
# compiled once per variant, and it also runs with the backend variants. With COMPONENTS (the complete list)
# it gets sets of its own, with the given devicetree and configuration, and runs with KW_TEST_VARIANTS.
# VARIANTS replaces either default by the names given, from both lists (a race test: c02; a boot test: c01).
# EXPECT is for a negative control, a test with a planted defect: it passes only if the test ends by itself with a
# failed check (FAIL) or reaches its time limit (TIMEOUT). See scripts/kwtest.py. Its area is called <area>_control.
# CONFIG and PIN are for the other options: those of KW_PROFILE_TEST and of the variant are pinned, a second
# value for one of them stops the configure step.
# A list without the kernel has no harness: the test brings main() and prints the same summary line. NO_HARNESS says
# that of a list with the kernel.
# DEFINES reaches every source of the executable, components included. It is for the defect that a negative control
# plants (KW_SIM_NO_BARRIER); an option of the firmware goes to CONFIG.
# WITHOUT: options of KW_PROFILE_TEST that keep their default in this area instead.
# COMPONENTS가 없으면 변형별로 한 번만 컴파일한 공유 집합 host_<variant>(KW_TEST_COMPONENTS)에 영역을 링크하며 백엔드 변형으로도
# 실행한다. COMPONENTS에 전체 목록을 주면 지정한 devicetree와 설정으로 자체 집합을 만들어 KW_TEST_VARIANTS로 실행한다. VARIANTS는
# 두 기본 목록에서 고른 이름으로 기본값을 대체한다(경쟁 테스트 c02, 부팅 테스트 c01). EXPECT는 결함을 심은 음성 대조군용이다. 검사
# 실패를 보고하고 스스로 끝나거나(FAIL) 제한 시간에 도달해야(TIMEOUT) 통과한다. scripts/kwtest.py를 참조한다. 영역 이름은
# <area>_control이다. KW_PROFILE_TEST와 변형의 옵션은 고정돼 있어 값을 또 지정하면 설정 단계가 멈춘다. CONFIG와 PIN은 그 밖의
# 옵션용이다. 커널이 없는 목록에는 하네스가 없어 테스트가 main()을 제공하고 같은 요약 행을 출력한다. 커널이 있는 목록에서 이
# 방식으로 실행하려면 NO_HARNESS를 쓴다. DEFINES는 컴포넌트를 포함한 실행 파일의 모든 소스에 적용된다. 음성 대조군에 결함을 심는
# 용도(KW_SIM_NO_BARRIER)이며 펌웨어 옵션은 CONFIG에 넣는다. WITHOUT은 이 영역에서 기본값을 유지할 KW_PROFILE_TEST 옵션이다.
function(kw_add_host_test area)
  set(more ${KW_SET_KEYWORDS})
  list(REMOVE_ITEM more SOURCES COMPONENTS)
  cmake_parse_arguments(A "NO_HARNESS" "EXPECT;EXTRA_DEVICE" "SOURCES;COMPONENTS;VARIANTS;DEFINES;WITHOUT;${more}" ${ARGN})
  if(NOT area MATCHES "^[a-z][a-z0-9_]*$")
    message(FATAL_ERROR "kw_add_host_test: '${area}': an area name is lower case letters, digits and _")
  endif()
  if(A_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR "kw_add_host_test(${area}): unknown argument: ${A_UNPARSED_ARGUMENTS}")
  endif()
  set(expect)
  if("${A_EXPECT}" MATCHES "^(FAIL|TIMEOUT)$")
    string(TOLOWER "--expect;${A_EXPECT}" expect)
  elseif(DEFINED A_EXPECT OR "EXPECT" IN_LIST A_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "kw_add_host_test(${area}): EXPECT is FAIL or TIMEOUT, not '${A_EXPECT}'")
  endif()
  set(rest)
  foreach(key ${more} DEFINES NO_HARNESS WITHOUT)
    if(A_${key} AND NOT A_COMPONENTS)
      message(FATAL_ERROR "kw_add_host_test(${area}): ${key} needs COMPONENTS: the shared sets are fixed")
    elseif(key MATCHES "^(DEFINES|NO_HARNESS|WITHOUT)$")
      continue()
    elseif(A_${key} AND NOT key STREQUAL "PIN")
      list(APPEND rest ${key} ${A_${key}})
    endif()
  endforeach()
  set(id ${area})
  if(A_VARIANTS)                                     # the area chooses its variants
                                                     # 영역에서 변형을 선택한다.
    set(variants)
    foreach(name ${A_VARIANTS})
      set(found ${KW_TEST_VARIANTS} ${KW_TEST_BACKEND_VARIANTS})
      list(FILTER found INCLUDE REGEX "^${name}:")
      if(NOT found)
        message(FATAL_ERROR "kw_add_host_test(${area}): no variant '${name}' in KW_TEST_VARIANTS or KW_TEST_BACKEND_VARIANTS")
      endif()
      list(APPEND variants ${found})
    endforeach()
  else()
    set(variants ${KW_TEST_VARIANTS})
    if(NOT A_COMPONENTS)
      list(APPEND variants ${KW_TEST_BACKEND_VARIANTS})
    endif()
  endif()
  set(profile ${KW_PROFILE_TEST})
  foreach(option ${A_WITHOUT})
    if(NOT "${profile}" MATCHES "(^|;)${option}=")
      message(FATAL_ERROR "kw_add_host_test(${area}): WITHOUT ${option}: KW_PROFILE_TEST does not set it")
    endif()
    list(FILTER profile EXCLUDE REGEX "^${option}=")
  endforeach()
  foreach(variant ${variants})
    string(REPLACE ":" ";" variant ${variant})
    list(GET variant 0 name)
    list(GET variant 1 cores)
    list(GET variant 2 tickless)
    list(GET variant 3 backend)
    string(REPLACE "-" "_" suffix ${name})
    set(pins ${profile} KW_CFG_NUM_CORES=${cores} KW_CFG_TICKLESS=${tickless}
             KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_${backend})
    if(A_COMPONENTS)
      set(set host_${id}_${suffix})
      kw_add_objects(${set} COMPONENTS ${A_COMPONENTS} PIN ${pins} ${A_PIN} ${rest})
      if(A_DEFINES)
        get_property(targets GLOBAL PROPERTY KW_SET_${set}_TARGETS)
        foreach(target ${targets})
          target_compile_definitions(${target} PRIVATE ${A_DEFINES})
        endforeach()
      endif()
    else()
      set(set host_${suffix})
      get_property(sets GLOBAL PROPERTY KW_SETS)
      if(NOT set IN_LIST sets)
        kw_add_objects(${set} COMPONENTS ${KW_TEST_COMPONENTS} PIN ${pins} KW_CFG_DRIVER_MODULES=1)
      endif()
    endif()
    foreach(key OBJECTS FLAGS INCLUDES)
      get_property(${key} GLOBAL PROPERTY KW_SET_${set}_${key})
    endforeach()

    set(harness ${KW_ROOT}/tests/harness/kw_test.c ${KW_ROOT}/tests/harness/kw_test_image.c)
    if(A_NO_HARNESS OR (A_COMPONENTS AND NOT "kernel" IN_LIST A_COMPONENTS))
      set(harness)
    endif()
    if(NOT A_COMPONENTS OR "module" IN_LIST A_COMPONENTS)
      list(APPEND harness ${KW_ROOT}/tests/harness/kw_test_modstub.c)      # weak: export table, module functions
          # 내보내기 테이블과 모듈 함수는 weak다.
    endif()
    set(fw 1)                                        # kw_test.c calls kw_fw_init() only where fw is linked
                                                     # kw_test.c는 fw를 링크할 때만 kw_fw_init()을 호출한다.
    if(A_COMPONENTS AND NOT "fw" IN_LIST A_COMPONENTS)
      set(fw 0)
    endif()
    set(exe t_${id}_${suffix})
    add_executable(${exe} ${A_SOURCES} ${harness} ${OBJECTS})
    target_include_directories(${exe} PRIVATE ${INCLUDES})
    target_compile_options(${exe} PRIVATE ${FLAGS})
    if(A_EXTRA_DEVICE)
      # A fixture belongs only to this test and its private driver objects.
      # 수동으로 구성한 장치는 이 시험과 이 시험 전용 드라이버에만 추가한다.
      if(NOT A_COMPONENTS OR NOT A_EXTRA_DEVICE MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "EXTRA_DEVICE needs a device class and a private object set")
      endif()
      string(TOUPPER "${A_EXTRA_DEVICE}" extra_class)
      set(extra "${CMAKE_CURRENT_BINARY_DIR}/${exe}_device.h")
      configure_file("${KW_ROOT}/tests/harness/kw_extra_device.h.in" "${extra}" @ONLY)
      get_property(targets GLOBAL PROPERTY KW_SET_${set}_TARGETS)
      foreach(target ${targets} ${exe})
        target_compile_options(${target} PRIVATE "SHELL:-include \"${extra}\"")
      endforeach()
    endif()
    target_compile_definitions(${exe} PRIVATE KW_TEST_FW=${fw} ${A_DEFINES})
    target_link_options(${exe} PRIVATE ${KW_CPU_FLAGS} ${KW_USER_FLAGS})     # a sanitizer needs its flag at the link, too
        # 새니타이저 플래그는 링크할 때도 필요하다.
    set(lock)
    if(KW_TEST_LOCK)
      set(lock --lock ${KW_TEST_LOCK})
    endif()
    add_test(NAME ${area}.${name}
      COMMAND ${KW_PYTHON} -B ${KW_ROOT}/scripts/kwtest.py run --exe $<TARGET_FILE:${exe}> --cores ${cores}
              ${expect} ${lock})
    string(REGEX REPLACE "^([0-9])$" "0\\1" padded ${cores})
    set(labels area-${area} cores-${padded})
    if(tickless)
      list(APPEND labels tickless)
    endif()
    if("${name}" MATCHES "^[^-]*-(.*)$")
      list(APPEND labels backend-${CMAKE_MATCH_1})
      set_property(GLOBAL APPEND PROPERTY KW_BACKEND_TESTS ${exe})
    else()
      set_property(GLOBAL APPEND PROPERTY KW_HOST_TESTS ${exe})
    endif()
    math(EXPR processors "${cores} + 2")
    # kwtest.py waits up to 1500 s for the lock and lets a test run for 150 s, 600 s at the very most (its hard
    # limit); CTest must not kill a test that only waits for its turn.
    # kwtest.py는 락을 최대 1500 s 기다리고 테스트를 150 s 동안 실행한다. 절대 한도는 600 s다. 차례를 기다리는 테스트를 CTest가
    # 종료하면 안 된다.
    set_tests_properties(${area}.${name} PROPERTIES LABELS "${labels}" RESOURCE_LOCK kw_host
                         PROCESSORS ${processors} TIMEOUT 2400)
  endforeach()
endfunction()

# Called at the end of tests/CMakeLists.txt. ctest gets --no-tests=error: a label that selects nothing is a
# failure, not a green run.
# tests/CMakeLists.txt 끝에서 호출한다. ctest에 --no-tests=error를 넘겨 레이블이 테스트를 하나도 선택하지 못하면 실패로 처리한다.
function(kw_test_targets)
  set(ctest ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} --no-tests=error --output-on-failure)
  get_property(tests GLOBAL PROPERTY KW_HOST_TESTS)
  get_property(backend_tests GLOBAL PROPERTY KW_BACKEND_TESTS)
  add_custom_target(check COMMAND ${ctest} -L "^area-" -LE "^backend-" USES_TERMINAL VERBATIM)
  add_dependencies(check ${tests})
  add_custom_target(check-tools COMMAND ${ctest} -L "^tool$" USES_TERMINAL VERBATIM)
  if(backend_tests)
    add_custom_target(check-backends COMMAND ${ctest} -L "^backend-" USES_TERMINAL VERBATIM)
    add_dependencies(check-backends ${backend_tests})
  endif()
endfunction()
