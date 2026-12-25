# What the pages say about bytes and cycles is measured with these programs: the smallest firmware (kw size) and the call paths of
# the kernel (cost/cost.py prints them for doc/generated/values.tsv).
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
  set(kw_files cost/cost.c cost/cost_dev.c)
  kw_add_image(doc_cost_1 COMPONENTS ${kw_parts} SOURCES ${kw_files} CONFIG KW_CFG_ARM_SYSTICK=0 PIN ${KW_PINS_ONE_CORE})
  kw_add_image(doc_cost_2 COMPONENTS ${kw_parts} SOURCES ${kw_files} CONFIG KW_CFG_ARM_SYSTICK=0)
  # The paths of data passing, poll and the work queues: cost/cost2.py.
  kw_add_image(doc_cost2_1 COMPONENTS ${kw_parts} work SOURCES cost/cost2.c CONFIG KW_CFG_ARM_SYSTICK=0 PIN ${KW_PINS_ONE_CORE})
  kw_add_image(doc_cost2_2 COMPONENTS ${kw_parts} work SOURCES cost/cost2.c CONFIG KW_CFG_ARM_SYSTICK=0)
endif()
