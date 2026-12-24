/* PLACEHOLDER chip "kwref_arm": work-arounds for the ROM code, chosen at run time by the ROM version.
 *
 * ROM masks are counted across all chips (contract 9.2), so a range names the same masks on every chip that inherits
 * this table. No ROM bug is known yet: the two entries show the form and touch no hardware. */
#include <kw/bl1.h>

#ifndef KWREF_ARM_FIX_TRACE
#define KWREF_ARM_FIX_TRACE(first_rom) ((void)0)     /* a host test defines it to see which entries ran */
#endif

static void fix_rom1_emmc_gate(void)    /* would open the clock gate of the eMMC host, had ROM 1 left it closed */
{
    KWREF_ARM_FIX_TRACE(1);
}

static void fix_no_rom(void)            /* would set up what the ROM otherwise has done before BL1 runs */
{
    KWREF_ARM_FIX_TRACE(0);
}

static const struct { uint16_t first, last; void (*fn)(void); } fixes[] = {
    { 1, 1, fix_rom1_emmc_gate },       /* ROM mask 1 only */
    { 0, 0, fix_no_rom },               /* BL1 started without a ROM of the contract (debugger) */
};

void kwref_arm_fixups(uint32_t rom)
{
    for (uint32_t i = 0; i < sizeof(fixes) / sizeof(fixes[0]); i++)
        if (rom >= fixes[i].first && rom <= fixes[i].last)
            fixes[i].fn();
}
