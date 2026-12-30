/* kw-rom: the delay. A loop of known cost, because no timer of the chip is known.
 * kw-rom의 지연 처리다. 칩 타이머를 알 수 없어 소요 시간을 아는 루프를 쓴다. */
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
