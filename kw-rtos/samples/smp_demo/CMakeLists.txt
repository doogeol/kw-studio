# The same demo twice: the second one keeps link-time optimisation of a firmware alive.
set(components kernel work fw arch arch_kernel arch_common soc board libc)
kw_add_image(smp_demo     COMPONENTS ${components} SOURCES main.c)
kw_add_image(smp_demo_lto COMPONENTS ${components} SOURCES main.c LTO ON)
