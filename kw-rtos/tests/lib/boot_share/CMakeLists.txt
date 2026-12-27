# The data format of kw/boot_share.h. No kernel is needed, only the harness.
# kw/boot_share.h의 데이터 형식이다. 커널 없이 테스트 실행 환경만 있으면 된다.
kw_add_host_test(boot_share SOURCES test_boot_share.c VARIANTS c01 COMPONENTS kernel arch arch_kernel arch_common soc crc)
