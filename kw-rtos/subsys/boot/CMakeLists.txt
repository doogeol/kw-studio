# Start from the information block of the boot contract, request to the next start (kw/boot.h). The reset code calls it, so
# every firmware image lists it, together with crc. KW_CFG_UPDATE: images written in the field (kw/update.h).
# KW_CFG_UPDATE_SHELL: the commands boot and update; needs the components shell, fmt and err.
kw_component(boot ENABLE KW_CFG_BOOT SOURCES kw_boot.c SOURCES_IF KW_CFG_UPDATE kw_update.c KW_CFG_UPDATE_SHELL kw_update_shell.c)
