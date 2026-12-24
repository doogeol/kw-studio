# Code that architectures share: atomic operations made of plain accesses, the two guards, the start of the other cores.
# Every firmware and host image with a kernel lists it.
# image.ld.in needs no rule: kw_add_image() preprocesses it.
kw_component(arch_common
  SOURCES kw_atomic_emul.c kw_smp_start.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK   kw_swlock.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SYNCLOCK kw_synclock.c)
