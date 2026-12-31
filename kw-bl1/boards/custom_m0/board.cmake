# This board supplies bl1_main() separately from the rest of its boot policy.
# 이 보드는 bl1_main()을 나머지 부팅 정책과 분리해 지정한다.
set(KW_BOARD_BASE ref_m0_n)
set(KW_BOARD_MAIN main.c)
set(KW_BOARD_SOURCES boot.c)
