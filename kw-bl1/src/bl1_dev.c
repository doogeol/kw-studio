/* kw-bl1: the medium layer: turns "block n of slot s" into an address on the medium that is open (contract 3), and
 * writes the one thing BL1 ever writes, a word of a slot's state record. A medium that board.h leaves out costs
 * nothing: its branches are constant false. */
#include "bl1.h"

/* The options of board.h, here because every BL1 has this file. The host tests have variables in their place. */
#ifndef KW_HOST_TEST
_Static_assert(KW_BL1_EMMC <= 2, "KW_BL1_EMMC is 0, 1 or 2");
_Static_assert(KW_BL1_TRIALS >= 1 && KW_BL1_TRIALS <= 4, "KW_BL1_TRIALS is 1 to 4: the state record has four tried words");
_Static_assert(KW_BL1_TRIAL_WDT_S <= 255, "KW_BL1_TRIAL_WDT_S is 0 to 255 seconds");
_Static_assert(KW_BL1_ROUNDS >= 1, "KW_BL1_ROUNDS is at least 1: with 0 BL1 would never ask the ROM for its recovery");
#endif

uint8_t dev_medium;
static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048 */

int dev_open(uint32_t m)
{
    dev_medium = (uint8_t)m;
    if (KW_BL1_EMMC && m == KW_BL1_EMMC)
        return emmc_init() && emmc_init();          /* identification gets a second try as well */
    if (KW_BL1_NOR && m == KW_MEDIUM_NOR)
        return nor_init();
    if (KW_BL1_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    for (; n; n--, blk++, dst += 512) {
        chip_wdt_kick();
        if (KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && dev_medium == KW_MEDIUM_EMMC_BOOT) {
            if (emmc_read(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + blk, dst))
                return -1;
        } else if (KW_BL1_EMMC == KW_MEDIUM_EMMC_USER && dev_medium == KW_MEDIUM_EMMC_USER) {
            if (emmc_read(0, 2048u + slot_blk[slot] + blk, dst))
                return -1;
        } else if (KW_BL1_NOR && dev_medium == KW_MEDIUM_NOR) {
            nor_read((slot_blk[slot] + blk) << 9, dst, 512);
        } else if (!KW_BL1_STREAM || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

/* Sets one word of the state record of a slot: bl1_blk holds the changed block 1, off is the word's offset. */
int dev_mark(uint32_t slot, uint32_t off)
{
    if (KW_BL1_EMMC == KW_MEDIUM_EMMC_BOOT && dev_medium == KW_MEDIUM_EMMC_BOOT)
        return emmc_write(2u - (slot & 1u), (slot > 2u ? 128u : 0u) + 1u, bl1_blk);
    if (KW_BL1_EMMC == KW_MEDIUM_EMMC_USER && dev_medium == KW_MEDIUM_EMMC_USER)
        return emmc_write(0, 2048u + slot_blk[slot] + 1u, bl1_blk);
    if (KW_BL1_NOR && dev_medium == KW_MEDIUM_NOR)
        return nor_program(((uint32_t)slot_blk[slot] << 9) + 512u + off, bl1_blk + off, 4);
    return -1;
}

void dev_close(void)
{
    if (KW_BL1_EMMC && dev_medium == KW_BL1_EMMC)
        emmc_done();                    /* CMD0: device idle, user area selected */
    else if (KW_BL1_STREAM && dev_medium == KW_MEDIUM_STREAM)
        uart_putc('K');
}
