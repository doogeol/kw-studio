/* kw-bl1: a delay counted in turns of a loop. kw,clock-hz and kw,loop-cycles of the devicetree give the turns of a millisecond;
 * tests/emu/test_waits.py measures it.
 * kw-bl1은 루프 반복 횟수로 지연 시간을 잰다. devicetree의 kw,clock-hz와 kw,loop-cycles로 1밀리초당 반복 횟수를 구하며
 * tests/emu/test_waits.py가 측정한다. */
#include <kw/driver.h>

void kw_delay_ms(uint32_t ms)
{
    volatile uint32_t n;

    for (; ms; ms--) {
        kw_wdt_feed();
        for (n = KW_LOOPS_PER_MS; n; n--)
            ;
    }
}
