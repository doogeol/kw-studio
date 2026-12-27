# The driver of the DW MSHC, with the cases that need an attached device (MMC_TEST_ATTACHED): those run the driver below the
# eMMC subsystem, and through it.
# DW MSHC 드라이버와 장치를 연결해야 하는 케이스(MMC_TEST_ATTACHED)다. 이 케이스들은 eMMC 서브시스템 아래의 드라이버를 직접
# 실행하고 서브시스템을 통해서도 실행한다.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)               # kw_dma_control()
                                                                # kw_dma_control() 호출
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
# 실제 커널에서 핸들러와 내부 DMA로 실행한다.
set(smp SOURCES test_dw_mshc_kernel.c ${world} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc)
kw_add_host_test(drv_mmc_dw_kernel VARIANTS c01 c04 ${smp} ${tree} ${on})
kw_add_host_test(drv_mmc_dw_dma_kernel VARIANTS c02 ${smp} ${dma})

# Negative controls, each with one defect: the errors of a response count only together with Command Done; a cause that follows the level of the FIFO stays enabled behind the last word; the
# causes are cleared before the command has ended; the buffer is given back before the internal DMA has stopped; a request that ends without the
# spinlock of the handler; an internal DMA that is started again behind an error of the bus without a reset of the controller.
# 음성 대조군마다 결함 하나를 넣는다. 응답 오류를 Command Done과 함께 올 때만 반영하거나 마지막 워드 뒤에도 FIFO 레벨에 따른
# 원인을 계속 활성화한다. 명령이 끝나기 전에 원인을 지우거나 내부 DMA가 멈추기 전에 버퍼를 돌려준다. 핸들러의 스핀락 없이 요청을
# 끝내거나 버스 오류 뒤 컨트롤러 리셋 없이 내부 DMA를 다시 시작한다.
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
