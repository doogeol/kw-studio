kw_component(kernel
  SOURCES  kw_kernel.c kw_sync.c kw_smp.c kw_ipc.c kw_heap.c kw_fault.c
  INCLUDES .                      # kw_internal.h: for the architecture code and the tests
  KINDS    firmware host)

# Work queues use only the public kernel API.
kw_component(work
  SOURCES kw_work.c
  ENABLE  KW_CFG_WORKQ
  KINDS   firmware host)
