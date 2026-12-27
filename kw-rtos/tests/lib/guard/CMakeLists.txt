# The helpers of all storage checks (kw/span.h) and the record of the trips (kw/guard.h).
# 모든 저장장치 검사의 도우미(kw/span.h)와 보호 기능 작동 기록(kw/guard.h)이다.
kw_add_host_test(span VARIANTS c01 SOURCES test_span.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc guard)
kw_add_host_test(storage_guard VARIANTS c01 c04 c04-swlock SOURCES test_guard.c COMPONENTS kernel work arch arch_kernel arch_common soc guard)
kw_add_host_test(storage_guard_no_latch VARIANTS c01 SOURCES test_guard.c COMPONENTS kernel work arch arch_kernel arch_common soc guard
                 CONFIG KW_CFG_STORAGE_GUARD_LATCH=0)
kw_add_host_test(storage_guard_small VARIANTS c01 SOURCES test_guard.c COMPONENTS kernel work arch arch_kernel arch_common soc guard
                 CONFIG KW_CFG_STORAGE_GUARD=1)

# Every helper with one sign or one argument wrong: test_span.c has to find each of them.
# 도우미마다 부호 하나나 인수 하나를 틀리게 한다. test_span.c가 전부 찾아야 한다.
set(header ${KW_ROOT}/include/kw/span.h)
file(READ ${header} text)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${header})
set(n 0)
foreach(pair "start <= limit &&|start < limit &&" "count <= limit - start|count < limit - start" "count <= limit - start|count <= limit + start"
             "start <= limit && count <= limit - start|start + count <= limit"
             "!__builtin_mul_overflow(a, b, out)|((*out = a * b), 1)" "!__builtin_add_overflow(a, b, out)|((*out = a + b), 1)"
             "a < b + bn|a <= b + bn" "b < a + an|b <= a + an" "an != 0u && bn != 0u &&|an != 0u &&" "an != 0u && bn != 0u &&|bn != 0u &&"
             "p != NULL &&|(void *)1 != NULL &&" "len <= UINTPTR_MAX - (uintptr_t)p|(uintptr_t)p + len != 0u"
             "(s->v ^ s->n) == 0xFFFFFFFFu|(s->v | s->n) == 0xFFFFFFFFu")
  string(REPLACE "|" ";" pair "${pair}")
  list(LENGTH pair parts)
  list(GET pair 0 good)
  if(parts EQUAL 2)
    list(GET pair 1 bad)
  else()                                             # the replacement has an "|" of its own
                                                     # 대체 문자열 자체에 "|"가 있다.
    list(SUBLIST pair 1 -1 bad)
    list(JOIN bad "|" bad)
  endif()
  string(REPLACE "${good}" "${bad}" defect "${text}")
  if(defect STREQUAL text)
    message(FATAL_ERROR "no text \"${good}\" in ${header}: adapt the planted defect")
  endif()
  math(EXPR n "${n} + 1")
  file(CONFIGURE OUTPUT span_${n}/kw/span.h CONTENT "${defect}" @ONLY)
  kw_add_host_test(span_${n}_control VARIANTS c01 SOURCES test_span.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc EXPECT FAIL)
  target_include_directories(t_span_${n}_control_c01 BEFORE PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/span_${n})
endforeach()
