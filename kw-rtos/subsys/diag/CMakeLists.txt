# Operating a device in use: identity, log, crash record, supervision, recovery, status and checked transfers. One source for
# every part, compiled where its option is on; with all of them off the component is empty. Needs mline and crc, for the
# commands shell, for the log work.
# 가동 중인 장치의 식별 정보, 로그, 비정상 종료 기록, 감시, 복구, 상태, 검증을 거친 전송을 담당한다. 기능마다 소스 하나를 두고
# 옵션이 켜진 곳에서만 컴파일한다. 모두 끄면 빈 구성 요소가 된다. mline과 crc가 필요하고 명령에는 shell, 로그에는 work가 필요하다.
kw_component(diag
  SOURCES    kw_diag.c
  SOURCES_IF KW_CFG_IMAGE_INFO   kw_ident.c
  SOURCES_IF KW_CFG_LOG_LEVEL    kw_log.c
  SOURCES_IF KW_CFG_CRASH_RECORD kw_crash.c
  SOURCES_IF KW_CFG_SUPERVISE    kw_sup.c
  SOURCES_IF KW_CFG_RECOVERY     kw_recovery.c
  SOURCES_IF KW_CFG_DIAG_SHELL   kw_diag_shell.c kw_status.c
  SOURCES_IF KW_CFG_XFER         kw_xfer.c)
