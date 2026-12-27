# Driver dwcmshc (Synopsys DWC_mshc, SDHCI registers) on its register model with the eMMC device model behind it.
# eMMC 장치 모델을 붙인 레지스터 모델에서 dwcmshc 드라이버(Synopsys DWC_mshc, SDHCI 레지스터)를 시험한다.
include(${CMAKE_CURRENT_LIST_DIR}/../dma/dma.inc)       # kw_dma_control()
                                                        # kw_dma_control() 호출
set(dir ${CMAKE_CURRENT_LIST_DIR})
set(models ${KW_ROOT}/tests/models)
set(world sdhci_fixture.c ${models}/dwcmshc_model.c ${models}/emmc_card_model.c ${models}/clk_reg_model.c)
set(tree DTS full DT_OVERLAYS ${dir}/sdhci.overlay.dts)
set(dma ${dir}/sdhci_dma.overlay.dts CONFIG KW_CFG_EMMC=1 KW_CFG_MMC_DMA=1)
set(pio CONFIG KW_CFG_EMMC=1)

# Below the subsystem: registers, polled. MMC_TEST_ATTACHED=1 adds the cases that need the protocol of subsys/emmc.
# 서브시스템 아래에서 레지스터를 폴링한다. MMC_TEST_ATTACHED=1이면 subsys/emmc 프로토콜이 필요한 케이스를 추가한다.
set(below VARIANTS c01 SOURCES test_dwcmshc.c ${world} ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc ${tree})

# From probe to remove, with interrupts and DMA. The test is the subsystem: its own kw_emmc_attach() and kw_emmc_detach() take
# the place of the sources that class mmc brings from subsys/emmc.
# 인터럽트와 DMA를 사용해 probe부터 remove까지 시험한다. 테스트가 서브시스템 역할을 한다. mmc 클래스가 subsys/emmc에서 가져오는
# 소스 대신 자체 kw_emmc_attach()와 kw_emmc_detach()를 쓴다.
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
# 해당 속성이 없는 보드는 옵션을 켜도 DMA가 없다.
sdhci_test(drv_mmc_sdhci_nodma ${line} ${pio} KW_CFG_MMC_DMA=1)

# Another chip: every property of the binding that the first one does not use.
# 다른 칩에서는 첫 번째 칩이 쓰지 않는 바인딩 속성을 모두 쓴다.
kw_add_host_test(drv_mmc_sdhci_soc VARIANTS c01 SOURCES test_dwcmshc_soc.c ${world} ${KW_TEST_STUB_KERNEL}
                 COMPONENTS arch soc ${tree} ${dir}/sdhci_soc.overlay.dts ${pio})
sdhci_alone(drv_mmc_sdhci_soc VARIANTS c01)

# On the real kernel: the handler on the interrupt core against threads of all cores.
# 실제 커널에서 인터럽트 코어의 핸들러와 모든 코어의 스레드를 경합시킨다.
set(smp SOURCES test_dwcmshc_smp.c ${world} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc ${tree})
sdhci_test(drv_mmc_sdhci_smp VARIANTS c01 c04 c02-swlock ${smp} ${pio})
sdhci_test(drv_mmc_sdhci_smp_dma VARIANTS c02 c04 ${smp} ${dma})

# Negative controls, each with one defect: the lines are not reset after an error; a long response that is not moved up; a data
# time-out that beats "transfer complete"; a write under the data time-out of the controller; a "ready" that is cleared after
# the block; a failed probe that leaves the clocks on; Block Count Enable with ADMA2; a buffer that is unmapped while the
# controller still masters the bus; a suspend that does not wait for the transfer.
# 음성 대조군마다 결함 하나를 넣는다. 오류 뒤 선을 리셋하지 않거나 긴 응답을 위로 옮기지 않거나 데이터 시간 초과를 "전송 완료"보다
# 우선한다. 컨트롤러의 데이터 시간 제한을 적용해 쓰거나 블록 뒤에 "준비됨"을 지우거나 probe 실패 뒤 클록을 켜 둔다. ADMA2에서
# Block Count Enable을 쓰거나 컨트롤러가 아직 버스 마스터인데 버퍼 매핑을 해제하거나 전송을 기다리지 않고 중단한다.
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
