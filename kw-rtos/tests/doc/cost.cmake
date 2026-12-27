# What the pages say about bytes and cycles is measured with these programs: the smallest firmware (kw size) and the call paths of
# the kernel (cost/cost.py prints them for doc/generated/values.tsv).
# 문서에 나오는 바이트 수와 사이클 수를 이 프로그램으로 측정한다. 최소 펌웨어는 kw size로 측정한다. 커널 호출 경로는
# cost/cost.py가 doc/generated/values.tsv용으로 출력한다.
if(KW_ARCH STREQUAL "sim")
  return()
endif()
# doc:begin image
set(kw_parts kernel arch arch_kernel arch_common soc board boot libc crc)
kw_add_image(doc_smallest
  COMPONENTS ${kw_parts}
  SOURCES    cost/smallest.c
  CONFIG     KW_CFG_DRIVER_MODEL=0)
# doc:end image
kw_add_image(doc_smallest_1 COMPONENTS ${kw_parts} SOURCES cost/smallest.c CONFIG KW_CFG_DRIVER_MODEL=0 PIN ${KW_PINS_ONE_CORE})
if("emu_m0" IN_LIST KW_SOC_CHAIN AND NOT KW_BOARD MATCHES "_s$")     # emu_m0, emu_m3: chips with two cores
    # emu_m0과 emu_m3는 코어가 두 개인 칩이다.
  set(kw_files cost/cost.c cost/cost_dev.c)
  kw_add_image(doc_cost_1 COMPONENTS ${kw_parts} SOURCES ${kw_files} CONFIG KW_CFG_ARM_SYSTICK=0 PIN ${KW_PINS_ONE_CORE})
  kw_add_image(doc_cost_2 COMPONENTS ${kw_parts} SOURCES ${kw_files} CONFIG KW_CFG_ARM_SYSTICK=0)
  # The paths of data passing, poll and the work queues: cost/cost2.py.
  # 데이터 전달, poll, 작업 큐 경로는 cost/cost2.py에서 측정한다.
  kw_add_image(doc_cost2_1 COMPONENTS ${kw_parts} work SOURCES cost/cost2.c CONFIG KW_CFG_ARM_SYSTICK=0 PIN ${KW_PINS_ONE_CORE})
  kw_add_image(doc_cost2_2 COMPONENTS ${kw_parts} work SOURCES cost/cost2.c CONFIG KW_CFG_ARM_SYSTICK=0)
endif()
