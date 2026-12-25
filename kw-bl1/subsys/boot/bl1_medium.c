/* kw-bl1: the medium layer: turns "block n of slot s" into an address on the medium that is open (contract 3), and
 * writes the one thing BL1 ever writes, a word of a slot's state record. A medium that the board does not use costs
 * nothing: its branches are constant false. */
#include <kw/bl1.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/serial.h>

/* The options of kw_config.h, here because every BL1 has this file. The host tests have variables in their place. */
#ifndef KW_HOST_TEST
_Static_assert(KW_CFG_BL1_TRIALS >= 1 && KW_CFG_BL1_TRIALS <= 4, "KW_CFG_BL1_TRIALS is 1 to 4: the state record has four tried words");
_Static_assert(KW_CFG_BL1_TRIAL_WDT_S <= 255, "KW_CFG_BL1_TRIAL_WDT_S is 0 to 255 seconds");
_Static_assert(KW_CFG_BL1_ROUNDS >= 1, "KW_CFG_BL1_ROUNDS is at least 1: with 0 BL1 would never ask the ROM for its recovery");
_Static_assert(2u * (KW_SLOT_BL1 + KW_SLOT_FW) == KW_BL1_NOR_CEIL, "the slots end where the driver of the NOR stops");
_Static_assert((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (KW_BL1_NOR_CEIL >> 9) : (KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_BL1_LBA_CEIL, "the slots end where the driver of the eMMC stops");
#endif

uint8_t medium_now;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */
/* Blocks BL1 may read of each: slot 1 and 2 are the ROM's; [0], the stream: the file of the largest image. */
static const uint16_t slot_len[5] = { KW_SLOT_FW >> 9, 0, 0, KW_SLOT_FW >> 9, KW_SLOT_FW >> 9 };

int medium_open(uint32_t m)
{
    medium_now = (uint8_t)m;
    if (KW_DT_BOOT_EMMC && m == KW_DT_BOOT_EMMC)
        return kw_mmc_init(KW_DEV_BOOT_MMC) && kw_mmc_init(KW_DEV_BOOT_MMC);    /* identification gets a second try as well */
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

/* Sets one word of the state record of a slot: bl1_blk holds the changed block 1, off is the word's offset. */
int medium_mark(uint32_t slot, uint32_t off)
{
    if (slot - 3u > 1u || off - 32u > 48u || (off & 15u))
        return -1;                      /* not one of the four tried words of a firmware slot */
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT)
        return kw_mmc_write(KW_DEV_BOOT_MMC, 2u - (slot & 1u), (slot > 2u ? 128u : 0u) + 1u, bl1_blk);
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER)
        return kw_mmc_write(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot] + 1u, bl1_blk);
    if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR)
        return kw_flash_program(KW_DEV_BOOT_FLASH, ((uint32_t)slot_blk[slot] << 9) + 512u + off, bl1_blk + off, 4);
    return -1;
}

void medium_close(void)
{
    if (KW_DT_BOOT_EMMC && medium_now == KW_DT_BOOT_EMMC)
        kw_mmc_done(KW_DEV_BOOT_MMC);   /* CMD0: device idle, user area selected */
    else if (KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) {
        kw_uart_putc(KW_DEV_RECOVERY_UART, 'K');
        kw_uart_flush(KW_DEV_RECOVERY_UART);            /* the firmware may set up the UART at once */
    }
}
