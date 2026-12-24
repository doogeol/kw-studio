/* kw-bl1: a delay counted in turns of a loop. kw,clock-hz and kw,loop-cycles of the devicetree give the turns of a millisecond;
 * tests/emu/test_waits.py measures it. */
#include <kw/bl1.h>

void kw_delay_ms(uint32_t ms)
{
    volatile uint32_t n;

    for (; ms; ms--) {
        kw_wdt_feed();
        for (n = KW_LOOPS_PER_MS; n; n--)
            ;
    }
}
