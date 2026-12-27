# The same demo twice: the second one keeps link-time optimisation of a firmware alive.
# 같은 데모를 두 번 빌드한다. 두 번째는 펌웨어의 링크 시간 최적화를 계속 검증하기 위한 것이다.
set(components kernel work fw arch arch_kernel arch_common soc board boot libc crc diag)      # diag: the identity of a release
    # diag는 릴리스 식별 정보를 제공한다.
# main() calls kw_dev_init(0) only, so the drivers of all other devices of the board would be dead code: DT_DEVICES early.
# main()은 kw_dev_init(0)만 호출하므로 다른 보드 장치의 드라이버는 쓰이지 않는다. DT_DEVICES early를 쓴다.
kw_add_image(smp_demo     COMPONENTS ${components} SOURCES main.c DT_DEVICES early CONFIG KW_CFG_FW=1)
kw_add_image(smp_demo_lto COMPONENTS ${components} SOURCES main.c DT_DEVICES early CONFIG KW_CFG_FW=1 LTO ON)
