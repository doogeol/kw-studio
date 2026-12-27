kw_component(kernel
  INCLUDES .                      # kw_internal.h: for the architecture code and the tests
                                  # 아키텍처 코드와 테스트에서 쓰는 kw_internal.h
  SOURCES  kw_kernel.c kw_sync.c kw_smp.c kw_ipc.c kw_heap.c kw_fault.c kw_app.c
  SOURCES_IF KW_CFG_SYS_HEAP kw_sys_heap.c
  # KW_CFG_HEAP_TLSF: third_party/tlsf is a part of kw_heap.c and includes headers of the C library that it does not need here.
  # KW_CFG_HEAP_TLSF를 쓰면 third_party/tlsf가 kw_heap.c의 일부가 되며 여기서는 필요 없는 C 라이브러리 헤더도 포함한다.
  FILE_OPTIONS kw_heap.c -I${KW_ROOT}/third_party/tlsf/libc)

kw_component(work
  SOURCES kw_work.c
  ENABLE  KW_CFG_WORKQ)

kw_component(trig
  INCLUDES .                      # kw_internal.h
                                  # kw_internal.h 헤더
  SOURCES kw_trig.c
  ENABLE  KW_CFG_TRIG)
