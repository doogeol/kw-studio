# modhost: a firmware for one core that takes loadable modules.
# modhost는 로드 가능한 모듈을 받는 단일 코어 펌웨어다.
kw_component(modhost_api SOURCES main.c INCLUDES .)
kw_add_image(modhost
  COMPONENTS modhost_api kernel work fw fs littlefs module shell fmt err boot crc arch arch_kernel arch_common soc board libc libgcc
  PIN        ${KW_PINS_ONE_CORE}
  CONFIG     KW_CFG_FW=1 KW_CFG_FS=1 KW_CFG_MODULES=1 KW_CFG_DRIVER_MODULES=1 KW_CFG_SHELL=1
  EXPORTS    ALL libgcc64 libgcc64s)      # it must take modules nobody knows yet: every group, and both 64-bit divisions
                                          # 아직 모르는 모듈도 받아야 하므로 모든 그룹과 두 종류의 64비트 나눗셈을 넣는다.
