# Pages of doc/kernel/ and doc/locks/.
foreach(name sem threads sched time mutex msgq passing event poll work memory irq errors atomic)
  kw_doc_snippet(${name})
endforeach()
kw_doc_snippet(locks CORES 1 CONFIG KW_CFG_LOCK_STATS=1)
# doc:begin config
kw_doc_snippet(actors COMPONENTS fw CONFIG KW_CFG_FW=1)
# doc:end config
