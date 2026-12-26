/* An application that writes to the eMMC of its board, if it has one, and copies with a DMA channel: what the door of the eMMC commands
 * costs, and that a board without an eMMC pays nothing. */
#include "devicetree_generated.h"
#include <kw/drivers/dma.h>
#include <kw/emmc.h>
#include <kw/kw.h>

int main(void);

int main(void)
{
    static uint8_t block[KW_MMC_BLOCK];
    static struct kw_dma_xfer copy = { .len = 4, .width = 4 };

    kw_kernel_init();
    (void)kw_dev_init(0);
    (void)kw_dev_init(1);
#if KW_DT_CLASS_MMC
    (void)kw_emmc_write(kw_dev_find("mmc0"), KW_EMMC_AREA_USER, 5, block, 1);
#endif
    (void)block;
#if KW_DT_CLASS_DMA
    (void)kw_dma_start(&kw_dev_dma0, 0, &copy);
#endif
    (void)copy;
    kw_kernel_start();
    return 0;
}
