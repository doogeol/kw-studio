# Operating a device in use: identity, log, crash record, supervision, recovery, status and checked transfers. One source for
# every part, compiled where its option is on; with all of them off the component is empty. Needs mline and crc, for the
# commands shell, for the log work.
kw_component(diag
  SOURCES    kw_diag.c
  SOURCES_IF KW_CFG_IMAGE_INFO   kw_ident.c
  SOURCES_IF KW_CFG_LOG_LEVEL    kw_log.c
  SOURCES_IF KW_CFG_CRASH_RECORD kw_crash.c
  SOURCES_IF KW_CFG_SUPERVISE    kw_sup.c
  SOURCES_IF KW_CFG_RECOVERY     kw_recovery.c
  SOURCES_IF KW_CFG_DIAG_SHELL   kw_diag_shell.c kw_status.c
  SOURCES_IF KW_CFG_XFER         kw_xfer.c)
