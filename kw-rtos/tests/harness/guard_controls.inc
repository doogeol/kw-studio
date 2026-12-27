# kw_guard_controls(<area> LAYERS <layer>... ALONE <layer>... PATH <layer>... TEST <arguments of kw_add_host_test>...)
# 호출 형식은 kw_guard_controls(<area> LAYERS <layer>... ALONE <layer>... PATH <layer>... TEST <kw_add_host_test의 인수>...)이다.
#
# Negative controls of storage guards (kw/guard.h, kw_sweep.h). The test runs again without each of LAYERS, one at a time: it has
# to fail, because a layer that nobody misses is not tested, and nothing forbidden may get through, because the other layers are
# there for that. Then it runs without all of PATH, the layers of one way to the device: now something has to get through, or
# the judges of the test are blind. ALONE names layers that stop what no other one is there for, such as a write to a closed area:
# without one of them something has to get through, too. Areas: <area>_no_<layer>_control and <area>_blind_control. TEST has no
# DEFINES of its own. tests/tools/guard_mutants.py wants a control of every layer.
# 저장장치 보호 기능(kw/guard.h, kw_sweep.h)의 음성 대조군이다. LAYERS의 계층을 한 번에 하나씩 빼고 다시 실행한다. 빠져도 알 수
# 없는 계층은 검사하지 못한 것이므로 테스트는 실패해야 한다. 다른 계층이 막아 주므로 금지된 동작이 통과해서도 안 된다. 다음에는
# 장치로 가는 한 경로의 계층인 PATH를 모두 뺀다. 이제는 일부 동작이 통과해야 한다. 그렇지 않으면 테스트가 문제를 감지하지 못한
# 것이다. ALONE은 닫힌 영역에 쓰는 것처럼 한 계층만 막는 동작이 있을 때 그 계층을 지정한다. 이를 하나 빼도 일부 동작이 통과해야
# 한다. 영역 이름은 <area>_no_<layer>_control과 <area>_blind_control이다. TEST에는 자체 DEFINES가 없다.
# tests/tools/guard_mutants.py는 모든 계층에 대조군을 요구한다.
function(kw_guard_controls area)
  cmake_parse_arguments(A "" "" "LAYERS;ALONE;PATH;TEST" ${ARGN})
  foreach(layer ${A_LAYERS})
    string(TOLOWER ${layer} name)
    kw_add_host_test(${area}_no_${name}_control ${A_TEST} DEFINES KW_SWEEP_MUTANT=1 "KW_GUARD_MUT=KW_GUARD_BIT(${layer})" EXPECT FAIL)
  endforeach()
  foreach(layer ${A_ALONE})
    string(TOLOWER ${layer} name)
    kw_add_host_test(${area}_no_${name}_control ${A_TEST} DEFINES KW_SWEEP_MUTANT=2 "KW_GUARD_MUT=KW_GUARD_BIT(${layer})" EXPECT FAIL)
  endforeach()
  set(all 0)
  foreach(layer ${A_PATH})
    string(APPEND all "+KW_GUARD_BIT(${layer})")
  endforeach()
  if(A_PATH)
    kw_add_host_test(${area}_blind_control ${A_TEST} DEFINES KW_SWEEP_MUTANT=2 "KW_GUARD_MUT=${all}" EXPECT FAIL)
  endif()
endfunction()
