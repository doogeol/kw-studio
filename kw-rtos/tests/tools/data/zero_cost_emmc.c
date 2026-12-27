/* An application that writes to the eMMC of its board, if it has one, and copies with a DMA channel: what the door of the eMMC commands
 * costs, and that a board without an eMMC pays nothing.
 * 보드에 eMMC가 있으면 거기에 쓰고 DMA 채널로 복사하는 앱이다. eMMC 명령의 접근 검사 비용과 eMMC가 없는 보드에서는 비용이 들지
 * 않는지를 본다. */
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
