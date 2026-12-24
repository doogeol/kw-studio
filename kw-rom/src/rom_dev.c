/* kw-rom: medium layer. Turns "block n of slot s" into a place on the medium that is open (contract 3). Which media a
 * ROM contains is fixed by KW_ROM_EMMC, KW_ROM_NOR and KW_ROM_STREAM of the board: the conditions below are constants,
 * so what is left out disappears and the linker drops its driver. There is no table of function pointers because that
 * would keep every driver in the ROM. */
#include "rom.h"

static uint8_t medium;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */

int dev_open(uint32_t m)
{
    medium = (uint8_t)m;
    if (KW_ROM_EMMC && m == KW_ROM_EMMC)
        return emmc_init() && emmc_init();          /* identification gets a second try as well */
    if (KW_ROM_NOR && m == KW_MEDIUM_NOR)
        return nor_init();
    if (KW_ROM_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    for (; n; n--, blk++, dst += 512) {
        chip_wdt_kick();
        if (KW_ROM_EMMC == KW_MEDIUM_EMMC_BOOT && medium == KW_MEDIUM_EMMC_BOOT) {
            if (emmc_read(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + blk, dst))
                return -1;
        } else if (KW_ROM_EMMC == KW_MEDIUM_EMMC_USER && medium == KW_MEDIUM_EMMC_USER) {
            if (emmc_read(0, 2048u + slot_blk[slot] + blk, dst))
                return -1;
        } else if (KW_ROM_NOR && medium == KW_MEDIUM_NOR) {
            if (nor_read((slot_blk[slot] + blk) << 9, dst, 512))
                return -1;
        } else if (!KW_ROM_STREAM || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

void dev_close(void)
{
    if (KW_ROM_EMMC && medium == KW_ROM_EMMC) {
        emmc_done();                    /* CMD0: device idle, user area selected */
    } else if (KW_ROM_STREAM && medium == KW_MEDIUM_STREAM) {
        uart_putc('K');
        uart_flush();                   /* the image may set up the UART in its first instructions: that would cut 'K' off */
    }
}
