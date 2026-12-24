/* PLACEHOLDER chip "kwc1": PLL set-up. The clock controller is unknown and its registers are invented: control at 0
 * (bit 0 PLL on, bit 1 CPU runs from the PLL), status at 4 (bit 0 locked). hooks.h names kwc1_clock_init() only when
 * chip.h gives a target, so on the reference chip nothing here is part of the image. */
#include <bl1.h>
#define C(off)     rd32(KW_CHIP_CLK_BASE + (off))
#define CW(off, v) wr32(KW_CHIP_CLK_BASE + (off), (v))

_Static_assert(KW_CHIP_PLL_HZ <= KW_CHIP_CLOCK_HZ, "KW_CHIP_CLOCK_HZ is the highest clock: every bound is derived from it");

static int pll_wait(void)
{
    uint32_t n = TMO(1);

    if (KW_CHIP_ERRATUM_PLL_SLOW_LOCK)
        n = TMO(10);
    while (!(C(4) & 1u)) {
        chip_wdt_kick();
        if (!--n)
            return -1;
    }
    return 0;
}

uint32_t kwc1_clock_init(void)
{
    CW(0, 1);
    if (pll_wait()) {
        CW(0, 0);                       /* no lock: the reset clock stays, every bound only gets longer */
        return 0;
    }
    CW(0, 3);
    return KW_CHIP_PLL_HZ;
}
