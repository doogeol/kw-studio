# modhost: a firmware for one core that takes loadable modules.
kw_component(modhost_api SOURCES main.c INCLUDES .)
kw_add_image(modhost
  COMPONENTS modhost_api kernel work fw fs littlefs module shell fmt err boot crc arch arch_kernel arch_common soc board libc libgcc
  PIN        ${KW_PINS_ONE_CORE}
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_SHELL=1
  EXPORTS    ALL libgcc64 libgcc64s)      # it must take modules nobody knows yet: every group, and both 64-bit divisions
