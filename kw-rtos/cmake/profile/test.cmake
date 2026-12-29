# What the host tests assume. Pinned in every host test set, together with KW_CFG_NUM_CORES,
# KW_CFG_TICKLESS and KW_CFG_ATOMIC_BACKEND of the variant.
# 호스트 테스트가 가정하는 값이다. 변형의 KW_CFG_NUM_CORES, KW_CFG_TICKLESS, KW_CFG_ATOMIC_BACKEND와 함께 모든 호스트 테스트
# 설정에 고정한다.
set(KW_PROFILE_TEST
    KW_CFG_PRIO_LEVELS=32 KW_CFG_TICK_HZ=1000 KW_CFG_TICK_CORE=0 KW_CFG_TIME_SLICE_TICKS=10
    # Exercise cross-core stealing and long slices in the legacy scheduler stress tests.
    # 기존 스트레스 시험은 코어 간 작업 이동과 여러 틱에 걸친 실행을 검사한다.
    KW_CFG_SMP_AUTO_MIGRATE=1 KW_CFG_LOCK_STATS=1
    KW_CFG_WORKQ=1 KW_CFG_SYS_WORKQ_STACK_SIZE=1024
    KW_CFG_FW=1 KW_CFG_FW_MAX_SIG=64 KW_CFG_FW_MAX_POOLS=3 KW_CFG_FW_MAX_ACTORS=32
    KW_CFG_SHELL=1 KW_CFG_SHELL_LINE=80 KW_CFG_SHELL_ARGS=8 KW_CFG_SHELL_HISTORY=4 KW_CFG_SHELL_THREADS=24
    KW_CFG_FS=1 KW_CFG_FS_CACHE=64 KW_CFG_FS_LOOKAHEAD=16 KW_CFG_FS_NAME_MAX=63
    KW_CFG_MODULES=1
    KW_CFG_LOG_TEXT=1)       # the object format of a host has no section for the dictionary
                             # 호스트 오브젝트 형식에는 사전용 섹션이 없다.
