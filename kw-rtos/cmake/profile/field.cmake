# What a product switches on to be observed, updated and repaired where it is used: identity, log (errors and warnings),
# crash record, recovery, the shell commands for them and the checked transfer. No board uses it by default. A board adds
# ${KW_PROFILE_FIELD} to its KW_BOARD_CONFIG; its images then need the shell (KW_CFG_SHELL=1), and with loadable modules a
# system work queue with a larger stack than that of KW_PROFILE_SMALL (the rules are at the end of include/kw/kw_config.h).
set(KW_PROFILE_FIELD
    KW_CFG_IMAGE_INFO=1
    KW_CFG_LOG_LEVEL=2
    KW_CFG_CRASH_RECORD=1
    KW_CFG_RECOVERY=1
    KW_CFG_DIAG_SHELL=1
    KW_CFG_XFER=1)
