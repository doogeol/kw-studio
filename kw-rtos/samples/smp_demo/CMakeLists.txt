# The same demo twice: the second one keeps link-time optimisation of a firmware alive.
set(components kernel work fw arch arch_kernel arch_common soc board boot libc crc diag)      # diag: the identity of a release
# main() calls kw_dev_init(0) only, so the drivers of all other devices of the board would be dead code: DT_DEVICES early.
kw_add_image(smp_demo     COMPONENTS ${components} SOURCES main.c DT_DEVICES early CONFIG KW_CFG_FW=1)
kw_add_image(smp_demo_lto COMPONENTS ${components} SOURCES main.c DT_DEVICES early CONFIG KW_CFG_FW=1 LTO ON)
