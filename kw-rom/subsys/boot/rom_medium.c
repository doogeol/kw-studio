/* kw-rom: medium layer. Turns "block n of slot s" into a place on the medium that is open (contract 3). Which media a ROM
 * contains is fixed by the devicetree of the board (KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR, KW_DT_BOOT_STREAM): the conditions below
 * are constants, so the branch of a medium that the board does not have disappears. Its device, KW_DEV_BOOT_..., then does not
 * exist: a use that is left over is an error of the linker (include/kw/device.h). */
#include <kw/rom.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/serial.h>

static uint8_t medium_now;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */
static const uint16_t slot_len[5] = {                           /* blocks of each; the stream: the file of the largest image */
    KW_SLOT_FW >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_FW >> 9, KW_SLOT_FW >> 9
};
_Static_assert(2u * (KW_SLOT_BL1 + KW_SLOT_FW) == KW_ROM_NOR_CEIL, "the slots end where the driver of the NOR stops");
_Static_assert((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (KW_ROM_NOR_CEIL >> 9) : (KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots end where the driver of the eMMC stops");

int medium_open(uint32_t m)
{
    medium_now = (uint8_t)m;
    if (KW_DT_BOOT_EMMC && m == KW_DT_BOOT_EMMC)
        return kw_mmc_init(KW_DEV_BOOT_MMC) && kw_mmc_init(KW_DEV_BOOT_MMC);    /* identification gets a second try, too */
    if (KW_DT_BOOT_NOR && m == KW_MEDIUM_NOR)
        return kw_flash_init(KW_DEV_BOOT_FLASH);
    if (KW_DT_BOOT_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    if (slot > 4u || !span_ok(blk, n, slot_len[slot]))
        return -1;                      /* whatever a header said: no read leaves its slot */
    for (; n; n--, blk++, dst += 512) {
        kw_wdt_feed();
        if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 2u - (slot & 1u), (slot > 2u ? 128u : 0u) + blk, dst))
                return -1;
        } else if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot] + blk, dst))
                return -1;
        } else if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR) {
            if (kw_flash_read(KW_DEV_BOOT_FLASH, (slot_blk[slot] + blk) << 9, dst, 512))
                return -1;
        } else if (!KW_DT_BOOT_STREAM || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

void medium_close(void)
{
    if (KW_DT_BOOT_EMMC && medium_now == KW_DT_BOOT_EMMC) {
        kw_mmc_done(KW_DEV_BOOT_MMC);           /* CMD0: device idle, user area selected */
    } else if (KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) {
        kw_uart_putc(KW_DEV_RECOVERY_UART, 'K');
        kw_uart_flush(KW_DEV_RECOVERY_UART);    /* else an image that sets up the UART at once would cut 'K' off */
    }
}
