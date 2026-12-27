# Pages of doc/kernel/ and doc/locks/.
# doc/kernel/과 doc/locks/의 페이지
foreach(name sem threads sched time mutex msgq passing event poll work memory irq errors atomic pipe reuse signal workstop msgqpeek)
  kw_doc_snippet(${name})
endforeach()
if(NOT KW_ARCH STREQUAL "sim")                       # on the host a thread does not run on the stack that it was given
                                                     # 호스트에서는 스레드가 전달받은 스택에서 실행되지 않는다.
  kw_doc_snippet(stacksize)
endif()
kw_doc_snippet(locks CORES 1 CONFIG KW_CFG_LOCK_STATS=1)
# doc:begin config
kw_doc_snippet(actors COMPONENTS fw CONFIG KW_CFG_FW=1)
# doc:end config
