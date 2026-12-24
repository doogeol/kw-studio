/* TEMPORARY template SoC: core index, inter-processor interrupt, start of the secondary cores, on
 * placeholder registers (kw_soc.h). */
#include "kw/kw.h"
#include "kw_board.h"
#include <kw_soc.h>

#define REG(addr) (*(volatile uint32_t *)(addr))

uint32_t kw_board_core_id(void) { return REG(KW_SOC_CORE_ID_ADDR); }
void kw_board_ipi_send(uint32_t core) { REG(KW_SOC_IPI_SET_ADDR) = 1u << core; }

#if defined(KW_IMAGE_FIRMWARE)            /* a boot image has no kernel and one core */
void kw_soc_ipi_isr(void)
{
    REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_board_core_id();
    if (KW_SOC_ERRATUM_IPI_CLEAR)
        REG(KW_SOC_IPI_CLR_ADDR) = 1u << kw_board_core_id();
    kw_ipi_isr();
}
#endif

void kw_soc_core_init(void) { REG(0xE000E100u) = 1u << KW_SOC_IPI_LINE; }    /* NVIC_ISER0 */

void board_init(void);
void board_init(void) { kw_soc_core_init(); }

void board_start_secondary_cores(void);
void board_start_secondary_cores(void)
{
    uint32_t c;
    for (c = 1; c < KW_CFG_NUM_CORES; c++)
        REG(KW_SOC_CORE_RUN_ADDR) = 1u << c;
}
