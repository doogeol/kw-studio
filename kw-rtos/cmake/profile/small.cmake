# Values that fit a chip with 64 KB of data RAM. Every target board starts from them and adds its own.
# 데이터 RAM 64 KB인 칩에 맞는 값이다. 모든 타깃 보드가 이 값에서 시작해 자체 값을 추가한다.
set(KW_PROFILE_SMALL
    KW_CFG_PRIO_LEVELS=8
    KW_CFG_IDLE_STACK_SIZE=128
    KW_CFG_HANDLER_STACK_SIZE=512
    KW_CFG_FW_MAX_SIG=32
    KW_CFG_FW_MAX_ACTORS=8
    KW_CFG_SYS_WORKQ_STACK_SIZE=512
    KW_CFG_SHELL_LINE=64
    KW_CFG_SHELL_HISTORY=1
    KW_CFG_SHELL_THREADS=8)
