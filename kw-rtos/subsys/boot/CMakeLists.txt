# Start from the information block of the boot contract, request to the next start (kw/boot.h). The reset code calls it, so
# every firmware image lists it, together with crc.
kw_component(boot ENABLE KW_CFG_BOOT SOURCES kw_boot.c)
