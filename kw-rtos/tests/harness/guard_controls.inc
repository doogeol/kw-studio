# kw_guard_controls(<area> LAYERS <layer>... ALONE <layer>... PATH <layer>... TEST <arguments of kw_add_host_test>...)
#
# Negative controls of storage guards (kw/guard.h, kw_sweep.h). The test runs again without each of LAYERS, one at a time: it has
# to fail, because a layer that nobody misses is not tested, and nothing forbidden may get through, because the other layers are
# there for that. Then it runs without all of PATH, the layers of one way to the device: now something has to get through, or
# the judges of the test are blind. ALONE names layers that stop what no other one is there for, such as a write to a closed area:
# without one of them something has to get through, too. Areas: <area>_no_<layer>_control and <area>_blind_control. TEST has no
# DEFINES of its own. tests/tools/guard_mutants.py wants a control of every layer.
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
