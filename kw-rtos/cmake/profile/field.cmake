# What a product switches on to be observed, updated and repaired where it is used: identity, log (errors and warnings),
# crash record, recovery, the shell commands for them and the checked transfer. No board uses it by default. A board adds
# ${KW_PROFILE_FIELD} to its KW_BOARD_CONFIG; its images then need the shell (KW_CFG_SHELL=1), and with loadable modules a
# system work queue with a larger stack than that of KW_PROFILE_SMALL (the rules are at the end of include/kw/kw_config.h).
# 제품을 현장에서 관찰하고 업데이트하고 복구할 때 켜는 기능이다. 식별 정보, 로그(오류와 경고), 크래시 기록, 복구, 관련 셸 명령과
# 검증을 거치는 전송을 포함한다. 기본으로 쓰는 보드는 없다. 보드는 KW_BOARD_CONFIG에 ${KW_PROFILE_FIELD}를 추가한다. 해당 이미지는
# 셸(KW_CFG_SHELL=1)이 필요하며 로드 가능한 모듈을 쓰면 KW_PROFILE_SMALL보다 스택이 큰 시스템 작업 큐가 필요하다(규칙은
# include/kw/kw_config.h 끝 참조).
set(KW_PROFILE_FIELD
    KW_CFG_IMAGE_INFO=1
    KW_CFG_LOG_LEVEL=2
    KW_CFG_CRASH_RECORD=1
    KW_CFG_RECOVERY=1
    KW_CFG_DIAG_SHELL=1
    KW_CFG_XFER=1)
