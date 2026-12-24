# The same demo twice: the second one keeps link-time optimisation of a firmware alive.
set(components kernel work fw arch arch_kernel soc board libc)
kw_add_image(smp_demo     KIND firmware COMPONENTS ${components} SOURCES main.c)
kw_add_image(smp_demo_lto KIND firmware COMPONENTS ${components} SOURCES main.c LTO ON)
