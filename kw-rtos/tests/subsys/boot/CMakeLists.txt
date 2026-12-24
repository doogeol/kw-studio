# Start from the information block. The component reads the RAM of boot_stub.c, for as many cores as the variant has.
set(list COMPONENTS kernel work arch arch_kernel arch_common soc boot crc)
set_property(SOURCE ${KW_ROOT}/subsys/boot/kw_boot.c PROPERTY COMPILE_OPTIONS -include ${CMAKE_CURRENT_SOURCE_DIR}/boot_stub.h)
kw_add_host_test(boot SOURCES test_boot.c boot_stub.c ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000)
# The reset clock of vectors I2 and I3, and a board that sets its clocks itself.
kw_add_host_test(boot_8mhz SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=8000000)
kw_add_host_test(boot_hook SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 c04 ${list}
  CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000 KW_CFG_BOARD_CLOCK_INIT=1)
# A chip with four cores, an image for one or two of them.
kw_add_host_test(boot_chip4 SOURCES test_boot.c boot_stub.c VARIANTS c01 c02 ${list} CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000
  DEFINES BOOT_STUB_CPUS=4)
# Storage devices are synced before a reset; the test has the function of the component storage.
kw_add_host_test(boot_storage SOURCES test_boot.c boot_stub.c VARIANTS c01 ${list}
  CONFIG KW_CFG_BOOT=1 KW_CFG_CPU_HZ=48000000 KW_CFG_STORAGE=1)
# A chip without such a stage: what kw/boot.h offers then.
kw_add_host_test(boot_off SOURCES test_boot_off.c VARIANTS c01 c04 ${list} CONFIG KW_CFG_BOOT=0)
