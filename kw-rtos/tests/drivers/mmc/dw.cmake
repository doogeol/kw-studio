# The driver of the DW MSHC, with the cases that need an attached device (MMC_TEST_ATTACHED): those run the driver below the
# eMMC subsystem, and through it.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(models ${KW_ROOT}/tests/models)
set(world dw_fixture.c mmc_walk.c ${models}/dw_mshc_model.c ${models}/emmc_card_model.c ${models}/kw_regfile.c)
set(suite SOURCES test_dw_mshc.c ${world} ${KW_TEST_STUB_KERNEL} VARIANTS c01 COMPONENTS arch soc DEFINES MMC_TEST_ATTACHED=1)
set(tree DTS full DT_OVERLAYS ${dir}/dw.overlay.dts)
set(on CONFIG KW_CFG_EMMC=1)
set(dma ${tree} ${dir}/dw_dma.overlay.dts ${on} KW_CFG_MMC_DMA=1)

kw_add_host_test(drv_mmc_dw ${suite} ${tree} ${on})
kw_add_host_test(drv_mmc_dw_dma ${suite} ${dma})
include(${KW_ROOT}/tests/harness/guard_controls.inc)
kw_guard_controls(drv_mmc_dw_dma LAYERS MMC_M3 MEM_M1 DMA_M2 TEST ${suite} ${dma})
kw_add_host_test(drv_mmc_dw_dma32 ${suite} ${dma} KW_CFG_DMA_CACHE_LINE=32)
kw_add_host_test(drv_mmc_dw_small ${suite} ${tree} ${dir}/derived/dw_small.overlay.dts ${on} KW_CFG_DRIVER_MODULES=1)

# On the real kernel, with the handler and with the internal DMA.
set(smp SOURCES test_dw_mshc_kernel.c ${world} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc)
kw_add_host_test(drv_mmc_dw_kernel VARIANTS c01 c04 ${smp} ${tree} ${on})
kw_add_host_test(drv_mmc_dw_dma_kernel VARIANTS c02 ${smp} ${dma})

# Negative controls, each with one defect: the errors of a response count only together with Command Done; a cause that follows the level of the FIFO stays enabled behind the last word; the
# causes are cleared before the command has ended; the buffer is given back before the internal DMA has stopped; a request that ends without the
# spinlock of the handler; an internal DMA that is started again behind an error of the bus without a reset of the controller.
set(driver ${KW_ROOT}/drivers/mmc/dw_mshc.c)
kw_dma_control(drv_mmc_dw_error_control ${driver} "err = dw_errors(st & DW_INT_CMD_ERR)"
               "err = (st & DW_INT_CD) == 0u ? 0u : dw_errors(st & DW_INT_CMD_ERR)" ${suite} ${tree} ${on})
kw_dma_control(drv_mmc_dw_level_control ${driver} "    if (d->words == 0u)\n        kw_reg_write32(b + DW_INTMASK, DW_INT_DMA);"
               "" ${suite} ${tree} ${on})
kw_dma_control(drv_mmc_dw_late_control ${driver} "        dw_poll(b + DW_STATUS, DW_STATUS_CMD_FSM, 0u) != KW_OK ||\n" ""
               ${suite} ${tree} ${on})
kw_dma_control(drv_mmc_dw_unmap_control ${driver} "    if (req->err != 0u && dw_cleanup(dev) != KW_OK && d->dma != 0u)"
               "    dw_dma_end(dev, req);\n    if (req->err != 0u && dw_cleanup(dev) != KW_OK && d->dma != 0u)" ${suite} ${dma})
set(end "    kw_reg_write32(b + DW_INTMASK, 0u);\n    kw_reg_write32(b + DW_RINTSTS, DW_INT_ALL);\n    if (r != KW_OK)\n        req->err |= KW_MMC_ERR_HOST;\n    d->req = NULL;\n    d->phase = DW_PH_IDLE;\n")
kw_dma_control(drv_mmc_dw_lock_control ${driver}
               "    key = kw_drv_spin_lock(&d->host.irq_lock);\n${end}    kw_drv_spin_unlock(&d->host.irq_lock, key);\n" "${end}"
               VARIANTS c02 ${smp} ${tree} ${on})
kw_dma_control(drv_mmc_dw_halt_control ${driver} "dev->data)->dma != 0u &&\n" "dev->data)->dma == 0xFFu &&\n" ${suite} ${dma})
