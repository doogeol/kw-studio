# The data format of kw/boot_share.h. No kernel is needed, only the harness.
kw_add_host_test(boot_share SOURCES test_boot_share.c VARIANTS c01 COMPONENTS kernel arch arch_kernel arch_common soc crc)
