/* kw-rom: medium layer. Turns "block n of slot s" into a place on the medium that is open (contract 3). Which media a ROM
 * contains is fixed by the devicetree of the board (KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR, KW_DT_BOOT_STREAM): the conditions below
 * are constants, so the branch of a medium that the board does not have disappears. Its device, KW_DEV_BOOT_..., then does not
 * exist: a use that is left over is an error of the linker (include/kw/device.h). */
#include <kw/rom.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/serial.h>

/* The medium opened last, twice, the second time inverted. A stray write to one of them must not send a read to another
 * medium: when they differ there is none, and every function here refuses. */
KW_HOST_STATIC uint32_t medium_is[2];

static uint32_t medium_cur(void)
{
    return medium_is[0] != ~medium_is[1] ? 0u : medium_is[0];
}

static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */
static const uint16_t slot_len[5] = {                           /* blocks of each; the stream: the file of the largest image */
    KW_SLOT_FW >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_FW >> 9, KW_SLOT_FW >> 9
};
_Static_assert(2u * (KW_SLOT_BL1 + KW_SLOT_FW) == KW_ROM_NOR_CEIL, "the slots end where the driver of the NOR stops");
_Static_assert((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (KW_ROM_NOR_CEIL >> 9) : (KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots end where the driver of the eMMC stops");
_Static_assert(KW_ROM_LBA_FLOOR + ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? KW_ROM_NOR_CEIL : KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots begin where the driver of the eMMC begins");

int medium_open(uint32_t m)
{
    medium_is[0] = m;
    medium_is[1] = ~m;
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
    uint32_t medium_now = medium_cur();

    if (slot > 4u || !span_ok(blk, n, slot_len[slot]))
        return -1;                      /* whatever a header said: no read leaves its slot */
    for (; n; n--, blk++, dst += 512) {
        kw_wdt_feed();
        if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 2u - (slot & 1u), slot > 2u ? 128u : 0u, blk, dst))
                return -1;
        } else if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot], blk, dst))
                return -1;
        } else if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR) {
            if (kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot], blk, dst))
                return -1;
        } else if (!(KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

_Static_assert(KW_ROM_NOR_CEIL == 0x100000u, "medium_repeats(): the partner of a block is half of the slots away, 1024 blocks");

/* A NOR ignores the address bits above its size: one of 512 KiB or less shows every block again 0x80000 bytes further on. */
int medium_repeats(uint32_t slot, const struct kw_img_hdr *h)
{
    const uint32_t *w = (const void *)rom_blk;

    if (!(KW_DT_BOOT_NOR && medium_cur() == KW_MEDIUM_NOR))
        return 0;
    return slot - 1u > 3u || kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot] ^ 1024u, 0, rom_blk) ||
           (w[0] == h->magic && w[31] == h->hdr_crc);
}

void medium_close(void)
{
    uint32_t medium_now = medium_cur();

    /* The name of the medium is lost: the device has to be idle all the same, but a host that was never started may have no clock. */
    if (KW_DT_BOOT_EMMC && (medium_now == KW_DT_BOOT_EMMC || (!medium_now && kw_mmc_known()))) {
        kw_mmc_done(KW_DEV_BOOT_MMC);           /* CMD0: device idle, user area selected */
    } else if (KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) {
        kw_uart_putc(KW_DEV_RECOVERY_UART, 'K');
        kw_uart_flush(KW_DEV_RECOVERY_UART);    /* else an image that sets up the UART at once would cut 'K' off */
    }
}
