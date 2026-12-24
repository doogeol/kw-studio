# The eMMC subsystem on a host without registers. Every case that needs no controller runs here: on the real kernel, and on the
# one-thread stand-in, whose virtual time lets a test wait for a limit of a minute.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(suites test_emmc_core.c test_emmc_errors.c test_emmc_pm.c test_emmc_board.c mmc_fixture.c fake_fixture.c ${KW_ROOT}/tests/models/emmc_card_model.c)
set(tree DTS full DT_OVERLAYS ${dir}/fake.overlay.dts)
set(on KW_CFG_EMMC=1 KW_CFG_STORAGE=1)
set(options KW_CFG_EMMC_CACHE=1 KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_RELIABLE=1 KW_CFG_EMMC_SLEEP=1 KW_CFG_EMMC_POWER_OFF_NOTIFY=1)

set(alone VARIANTS c01 SOURCES ${suites} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc storage ${tree} DEFINES MMC_STAND_IN=1)
kw_add_host_test(drv_mmc_fake_time ${alone} CONFIG ${on})
kw_add_host_test(drv_mmc_fake_hz100 ${alone} WITHOUT KW_CFG_TICK_HZ CONFIG ${on} KW_CFG_TICK_HZ=100)
kw_add_host_test(drv_mmc_fake_options_time ${alone} CONFIG ${on} ${options})

# Negative controls, each with one defect: a set-up after an error that changes the clock of the data transfer; a failed transfer
# that is not stopped; a cache that is flushed while the device is still busy.
set(core ${KW_ROOT}/subsys/emmc/kw_emmc.c)
kw_dma_control(drv_mmc_fake_clock_control ${core} "    id->csd_blocks = " "    c->hz = id->legacy_hz;\n    id->csd_blocks = "
               ${alone} CONFIG ${on})
kw_dma_control(drv_mmc_fake_stop_control ${core} "(void)kw_emmc_cmd(dev, EMMC_STOP, 0, KW_MMC_RSP_R1B, NULL);" ";" ${alone} CONFIG ${on})
kw_dma_control(drv_mmc_fake_flush_control ${core} "(kw_emmc_wait_busy(dev, EMMC_FLUSH_MS) != KW_OK || " "(" ${alone}
               CONFIG ${on} ${options})

set(kernel SOURCES ${suites} test_emmc_fs.c ${KW_TEST_POOL}
  COMPONENTS kernel work arch arch_kernel arch_common soc fs littlefs storage ${tree})
set(cache DEFINES MMC_WITH_FS=1 WITHOUT KW_CFG_SHELL KW_CFG_FS_CACHE CONFIG ${on} KW_CFG_FS_CACHE=512)
kw_add_host_test(drv_mmc_fake VARIANTS c01 c04 ${kernel} ${cache})
kw_add_host_test(drv_mmc_fake_options VARIANTS c02 ${kernel} ${cache} ${options})
# The small cache of the other tests: no file system on an eMMC.
kw_add_host_test(drv_mmc_fake_small_cache VARIANTS c01 ${kernel} DEFINES MMC_WITH_FS=2 WITHOUT KW_CFG_SHELL CONFIG ${on})

foreach(target time_c01 hz100_c01 options_time_c01 clock_control_c01 stop_control_c01 flush_control_c01
               c01 c04 options_c02 small_cache_c01)
  target_include_directories(t_drv_mmc_fake_${target} PRIVATE ${KW_ROOT}/tests/drivers/block)
endforeach()
