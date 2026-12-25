# Driver pl080: the common suite on a PL080 and on the PL081, with the cases of test_pl080.c.
include(${CMAKE_CURRENT_LIST_DIR}/dma.inc)
set(dir ${CMAKE_CURRENT_LIST_DIR})
set(pl080_bench bench_pl080.c ${dma_models}/pl080_model.c ${dma_models}/clk_reg_model.c)
set(pl080 ${dma_suite} test_pl080.c ${pl080_bench} ${dma_args} ${dir}/pl080.overlay.dts)

kw_add_host_test(dma_pl080 ${pl080} CONFIG KW_CFG_PL080_LLI=4 KW_CFG_DMA_CYCLIC=1 KW_CFG_DRIVER_DEBUG=1)
kw_add_host_test(dma_pl080_min ${pl080})
kw_add_host_test(dma_pl080_l32 ${pl080} ${dir}/pl080_m2.overlay.dts
                 CONFIG KW_CFG_PL080_LLI=3 KW_CFG_DMA_CACHE_LINE=32 KW_CFG_DMA_CHANNELS=32)
kw_add_host_test(dma_pl080_noitem ${pl080} ${dir}/pl080_periph2.overlay.dts CONFIG KW_CFG_DMA_CYCLIC=1)
kw_add_host_test(dma_pl081 ${pl080} ${dir}/pl081.overlay.dts CONFIG KW_CFG_DMA_CHANNELS=2 KW_CFG_PL080_LLI=2)
# Fewer slots than the hardware has channels: those above them are nobody's, but the probe has to stop them.
kw_add_host_test(dma_pl080_slots ${pl080} ${dir}/pl080_slots.overlay.dts CONFIG KW_CFG_PL080_LLI=2 KW_CFG_DMA_CHANNELS=4)
# The same on hardware that does everything that errata and manual allow (bench_pl080.h).
kw_add_host_test(dma_pl080_errata ${pl080} CONFIG KW_CFG_PL080_LLI=4 KW_CFG_DMA_CYCLIC=1 DEFINES PL080_BENCH_ERRATA=1)

# On the real kernel: the handler on the interrupt core against threads on other cores.
set(smp SOURCES dma_smp.c ${dma_bench} ${pl080_bench} ${KW_TEST_POOL} COMPONENTS kernel work arch arch_kernel arch_common soc
    DTS full DT_OVERLAYS ${dir}/dmatest.overlay.dts ${dir}/pl080.overlay.dts CONFIG KW_CFG_PL080_LLI=2)
kw_add_host_test(dma_smp VARIANTS c02 c04 ${smp})

# Negative controls, each with one defect. A handler that ignores the end of the last block while the enabled bit has not fallen
# yet; global registers that are read once (erratum 756021); an abort that does not wait for the channel to be off; a chain whose
# blocks end in the middle of a burst; on two cores, a handler that does not take the lock.
set(driver ${KW_ROOT}/drivers/dma/pl080.c)
set(lists CONFIG KW_CFG_PL080_LLI=4 KW_CFG_DMA_CYCLIC=1)
kw_dma_control(dma_pl080_end_control ${driver} "if (r == KW_OK && (kw_reg_read32(ch + PL080_CH_LLI) != 0u ||"
               "if (r == KW_OK && (1 || kw_reg_read32(ch + PL080_CH_LLI) != 0u ||" ${pl080} ${lists})
kw_dma_control(dma_pl080_erratum_control ${driver} "    (void)kw_reg_read32(base + off);\n" "" ${pl080} ${lists})
kw_dma_control(dma_pl080_abort_control ${driver} "KW_BIT(chan), 0u, KW_CFG_DMA_TIMEOUT_US)" "0u, 0u, KW_CFG_DMA_TIMEOUT_US)" ${pl080} ${lists})
kw_dma_control(dma_pl080_block_control ${driver} "blk &= ~((2u << bcode) - 1u);" "blk &= ~0u;" ${pl080} ${lists})
kw_dma_control(dma_smp_control ${driver} "    int r, s, n = 0;\n\n    key = kw_drv_spin_lock(&d->ctlr.lock);"
               "    int r, s, n = 0;\n    kw_drv_spin_t none = { 0 };\n\n    key = kw_drv_spin_lock(&none);" VARIANTS c02 ${smp})
