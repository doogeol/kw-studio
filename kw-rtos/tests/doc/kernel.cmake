# Pages of doc/kernel/ and doc/locks/.
foreach(name sem threads sched time mutex msgq passing event poll work memory irq errors atomic pipe reuse signal workstop msgqpeek)
  kw_doc_snippet(${name})
endforeach()
if(NOT KW_ARCH STREQUAL "sim")                       # on the host a thread does not run on the stack that it was given
  kw_doc_snippet(stacksize)
endif()
kw_doc_snippet(locks CORES 1 CONFIG KW_CFG_LOCK_STATS=1)
# doc:begin config
kw_doc_snippet(actors COMPONENTS fw CONFIG KW_CFG_FW=1)
# doc:end config
