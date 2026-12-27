# Compile-only sets: configurations that broke the build before. Part of all, never linked. DTS none: the
# rule "not more cores than cpu nodes" is about images. Every set pins its own backend: the one of the board may
# be right for its number of cores only.
# 과거 빌드가 깨졌던 구성을 컴파일만 한다. all에 포함하지만 링크하지 않는다. DTS는 none이다. 코어 수가 cpu 노드 수를 넘지 않아야
# 한다는 규칙은 이미지에 적용된다. 보드의 백엔드는 해당 보드의 코어 수에만 맞을 수 있어 구성마다 백엔드를 고정한다.
set(portable kernel work fw fs littlefs module shell fmt err arch_common libc)
# Off by default: without these values the sets would compile the kernel alone.
# 기본값은 꺼짐이다. 이 값이 없으면 각 구성은 커널만 컴파일한다.
set(on KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_SHELL=1 KW_CFG_DRIVER_MODULES=1)
set(up ${KW_PINS_ONE_CORE} ${on})
if(KW_ARCH STREQUAL "sim")
  # -Warray-bounds of the host clang; the other breakers show with ARM GCC only.
  # 호스트 clang의 -Warray-bounds 경고다. 다른 문제는 ARM GCC에서만 드러난다.
  kw_add_objects(chk_hist1 COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1 KW_CFG_SHELL_LINE=64)
else()
  kw_add_objects(chk_max DTS none COMPONENTS ${portable}
    PIN ${on} KW_CFG_NUM_CORES=32 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK KW_CFG_PRIO_LEVELS=32 KW_CFG_LOCK_STATS=1)
  kw_add_objects(chk_o2_up DTS none COMPONENTS ${portable} OPTIMIZE -O2 PIN ${up})
  kw_add_objects(chk_min DTS none COMPONENTS ${portable}
    PIN ${up} KW_CFG_PRIO_LEVELS=4 KW_CFG_SHELL_HISTORY=0 KW_CFG_SHELL_THREADS=1 KW_CFG_FW_MAX_ACTORS=1
        KW_CFG_FW_MAX_SIG=1 KW_CFG_FW_MAX_POOLS=1)
  kw_add_objects(chk_hist1 DTS none COMPONENTS ${portable} PIN ${up} KW_CFG_SHELL_HISTORY=1)
  # The other engine of the heap, its smallest table, and kw_malloc(), as code of every CPU.
  # 모든 CPU에서 힙의 다른 구현과 가장 작은 테이블, kw_malloc()을 컴파일한다.
  kw_add_objects(chk_heap DTS none COMPONENTS ${portable}
    PIN ${up} KW_CFG_HEAP_TLSF=1 KW_CFG_HEAP_TLSF_MAX_LOG2=10 KW_CFG_HEAP_TLSF_SL_LOG2=2 KW_CFG_SYS_HEAP=1 KW_CFG_MEM_STATS=1)
endif()

# kw_atomic_get() and kw_atomic_set() are compiler barriers in every build: the accesses are counted in the objects.
# tests/tools/test_order_patterns.py does it for the other CPUs, backends and module files.
# kw_atomic_get()과 kw_atomic_set()은 모든 빌드에서 컴파일러 배리어다. 오브젝트에서 접근 횟수를 센다. 다른 CPU, 백엔드, 모듈
# 파일은 tests/tools/test_order_patterns.py가 검사한다.
if(KW_ARCH STREQUAL "arm")
  kw_add_objects(chk_order_up DTS none COMPONENTS arch_common SOURCES order_patterns.c PIN ${KW_PINS_ONE_CORE})
  kw_add_objects(chk_order_sw DTS none COMPONENTS arch_common SOURCES order_patterns.c OPTIMIZE -O2
    PIN KW_CFG_NUM_CORES=2 KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK)
  set(stamps)
  foreach(set chk_order_up chk_order_sw)
    set(stamp ${CMAKE_BINARY_DIR}/images/${set}/order.ok)
    add_custom_command(OUTPUT ${stamp}
      COMMAND ${KW_PYTHON} -B ${CMAKE_CURRENT_SOURCE_DIR}/order_patterns.py ${CMAKE_OBJDUMP}
              "$<TARGET_OBJECTS:${set}.normal>"
      COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
      DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/order_patterns.py "$<TARGET_OBJECTS:${set}.normal>"
      COMMENT "Order of accesses in ${set}"
      COMMAND_EXPAND_LISTS VERBATIM)
    list(APPEND stamps ${stamp})
  endforeach()
  add_custom_target(chk_order ALL DEPENDS ${stamps})
  add_dependencies(chk_order chk_order_up.normal chk_order_sw.normal)
endif()

add_subdirectory(diag)
