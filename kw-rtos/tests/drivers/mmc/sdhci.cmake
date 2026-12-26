# Driver dwcmshc (Synopsys DWC_mshc, SDHCI registers) on its register model with the eMMC device model behind it.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)       # kw_dma_control()
set(dir ${CMAKE_CURRENT_LIST_DIR})
set(models ${KW_ROOT}/tests/models)
set(world sdhci_fixture.c ${models}/dwcmshc_model.c ${models}/emmc_card_model.c ${models}/clk_reg_model.c)
set(tree DTS full DT_OVERLAYS ${dir}/sdhci.overlay.dts)
set(dma ${dir}/sdhci_dma.overlay.dts CONFIG KW_CFG_EMMC=1 KW_CFG_MMC_DMA=1)
set(pio CONFIG KW_CFG_EMMC=1)

# Below the subsystem: registers, polled. MMC_TEST_ATTACHED=1 adds the cases that need the protocol of subsys/emmc.
set(below VARIANTS c01 SOURCES test_dwcmshc.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})

# From probe to remove, with interrupts and DMA. The test is the subsystem: its own kw_emmc_attach() and kw_emmc_detach() take
# the place of the sources that class mmc brings from subsys/emmc.
function(sdhci_alone area)
  cmake_parse_arguments(A "" "" "VARIANTS;SOURCES" ${ARGN})
  foreach(variant ${A_VARIANTS})
    string(REPLACE "-" "_" variant ${variant})
    set(target host_${area}_${variant}.normal)
    get_target_property(files ${target} SOURCES)
    set(kept ${files})
    list(FILTER kept EXCLUDE REGEX "/subsys/emmc/kw_emmc[a-z_]*[.]c$")
    if(kept STREQUAL files)
      message(FATAL_ERROR "${area}: the driver set has no source of subsys/emmc")
    endif()
    set_property(TARGET ${target} PROPERTY SOURCES ${kept})
  endforeach()
endfunction()
function(sdhci_test area)
  kw_add_host_test(${area} ${ARGN})
  sdhci_alone(${area} ${ARGN})
endfunction()

sdhci_test(drv_mmc_sdhci ${below} ${pio})
kw_add_host_test(drv_mmc_sdhci_attached ${below} DEFINES MMC_TEST_ATTACHED=1 ${pio})
set(line VARIANTS c01 SOURCES test_dwcmshc_line.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})
sdhci_test(drv_mmc_sdhci_line ${line} ${pio})
sdhci_test(drv_mmc_sdhci_dma ${line} ${dma})
include(${KW_ROOT}/tests/harness/guard_controls.inc)
kw_guard_controls(drv_mmc_sdhci_dma LAYERS MMC_M3 TEST ${line} ${dma})
sdhci_alone(drv_mmc_sdhci_dma_no_mmc_m3_control ${line})
sdhci_test(drv_mmc_sdhci_dma32 ${line} ${dma} KW_CFG_DMA_CACHE_LINE=32)
# The option on a board without the property: no DMA.
sdhci_test(drv_mmc_sdhci_nodma ${line} ${pio} KW_CFG_MMC_DMA=1)

# Another chip: every property of the binding that the first one does not use.
kw_add_host_test(drv_mmc_sdhci_soc VARIANTS c01 SOURCES test_dwcmshc_soc.c ${world} ${KW_TEST_STUB_KERNEL}
                 COMPONENTS arch soc ${tree} ${dir}/sdhci_soc.overlay.dts ${pio})
sdhci_alone(drv_mmc_sdhci_soc VARIANTS c01)

# On the real kernel: the handler on the interrupt core against threads of all cores.
set(smp SOURCES test_dwcmshc_smp.c ${world} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc ${tree})
sdhci_test(drv_mmc_sdhci_smp VARIANTS c01 c04 c02-swlock ${smp} ${pio})
sdhci_test(drv_mmc_sdhci_smp_dma VARIANTS c02 c04 ${smp} ${dma})

# Negative controls, each with one defect: the lines are not reset after an error; a long response that is not moved up; a data
# time-out that beats "transfer complete"; a write under the data time-out of the controller; a "ready" that is cleared after
# the block; a failed probe that leaves the clocks on; Block Count Enable with ADMA2; a buffer that is unmapped while the
# controller still masters the bus; a suspend that does not wait for the transfer.
set(driver ${KW_ROOT}/drivers/mmc/dwcmshc.c)
kw_dma_control(drv_mmc_sdhci_reset_control ${driver} "    if (req->err != 0u)\n        (void)sdh_recover(b);"
               "    if (0)\n        (void)sdh_recover(b);" ${below} ${pio})
sdhci_alone(drv_mmc_sdhci_reset_control ${below})
kw_dma_control(drv_mmc_sdhci_long_control ${driver} "w << 8 | below >> 24" "w | (below & 0u)" ${below} ${pio})
sdhci_alone(drv_mmc_sdhci_long_control ${below})
kw_dma_control(drv_mmc_sdhci_both_control ${driver} "es &= ~SDH_EIS_DAT_TOUT;" "es |= 0u;" ${below} ${pio})
sdhci_alone(drv_mmc_sdhci_both_control ${below})
kw_dma_control(drv_mmc_sdhci_busy_control ${driver} "? SDH_EIE_WRITE : SDH_EIE_ALL" "? SDH_EIE_ALL : SDH_EIE_ALL" ${line} ${pio})
sdhci_alone(drv_mmc_sdhci_busy_control ${line})
kw_dma_control(drv_mmc_sdhci_late_control ${driver} "            d->blocks--;\n"
               "            d->blocks--;\n            kw_reg_write16(b + SDH_NIS, (uint16_t)(ns & SDH_NIS_ALL));\n" ${line} ${pio})
sdhci_alone(drv_mmc_sdhci_late_control ${line})
kw_dma_control(drv_mmc_sdhci_clocks_control ${driver} "    if (r != KW_OK) {\n        (void)sdh_stop(dev);\n        sdh_dma_teardown"
               "    if (r != KW_OK) {\n        sdh_dma_teardown" ${line} ${pio})
sdhci_alone(drv_mmc_sdhci_clocks_control ${line})
kw_dma_control(drv_mmc_sdhci_count_control ${driver} "(dma != 0u ? SDH_TM_DMA : req->blocks > 1u ? SDH_TM_BCE : 0u)"
               "(dma != 0u ? SDH_TM_DMA : 0u) | (req->blocks > 1u ? SDH_TM_BCE : 0u)" ${line} ${dma})
sdhci_alone(drv_mmc_sdhci_count_control ${line})
kw_dma_control(drv_mmc_sdhci_unmap_control ${driver} "    if (req->err != 0u && sdh_recover(b) != KW_OK && d->dma != 0u)"
               "    sdh_dma_end(dev, req);\n    if (req->err != 0u && sdh_recover(b) != KW_OK && d->dma != 0u)" ${line} ${dma})
sdhci_alone(drv_mmc_sdhci_unmap_control ${line})
kw_dma_control(drv_mmc_sdhci_smp_control ${driver}
               "    int r = kw_mmc_host_lock(dev);\n\n    if (r != KW_OK)\n        return r;\n    r = kw_emmc_detach"
               "    int r;\n\n    r = kw_emmc_detach" VARIANTS c02 ${smp} ${pio})
sdhci_alone(drv_mmc_sdhci_smp_control VARIANTS c02)
