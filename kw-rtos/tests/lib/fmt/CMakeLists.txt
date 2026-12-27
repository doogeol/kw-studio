kw_add_host_test(fmt SOURCES test_fmt.c)

set(alone SOURCES test_fmt.c COMPONENTS kernel arch arch_kernel arch_common soc fmt)
kw_add_host_test(fmt_ll ${alone} VARIANTS c01 c04 CONFIG KW_CFG_FMT_LL=1)
# Negative control: the sink of the test forgets the last character of every buffer. It has to be noticed.
# 음성 대조군으로 테스트의 출력 함수가 버퍼마다 마지막 문자를 빠뜨린다. 반드시 감지해야 한다.
kw_add_host_test(fmt_control ${alone} VARIANTS c01 EXPECT FAIL DEFINES FMT_LOSSY_SINK)
