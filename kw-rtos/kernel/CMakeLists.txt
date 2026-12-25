kw_component(kernel
  INCLUDES .                      # kw_internal.h: for the architecture code and the tests
  SOURCES  kw_kernel.c kw_sync.c kw_smp.c kw_ipc.c kw_heap.c kw_fault.c kw_app.c
  SOURCES_IF KW_CFG_SYS_HEAP kw_sys_heap.c
  # KW_CFG_HEAP_TLSF: third_party/tlsf is a part of kw_heap.c and includes headers of the C library that it does not need here.
  FILE_OPTIONS kw_heap.c -I${KW_ROOT}/third_party/tlsf/libc)

kw_component(work
  SOURCES kw_work.c
  ENABLE  KW_CFG_WORKQ)

kw_component(trig
  INCLUDES .                      # kw_internal.h
  SOURCES kw_trig.c
  ENABLE  KW_CFG_TRIG)
