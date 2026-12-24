/* kw-rom: the delay. A loop of known cost, because no timer of the chip is known. */
#include <kw/rom.h>

void kw_delay_ms(uint32_t ms)
{
    volatile uint32_t n;

    for (; ms; ms--) {
        kw_wdt_feed();
        for (n = KW_LOOPS_PER_MS; n; n--)
            ;
    }
}
