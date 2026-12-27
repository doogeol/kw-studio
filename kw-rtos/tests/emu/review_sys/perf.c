/* Workloads for the speed measurements; each is called on every core with its number in r0 (see perf_sys.py).
 * 속도 측정용 작업이다. 각 코어에서 r0에 코어 번호를 넣고 각 작업을 호출한다(perf_sys.py 참조). */
#include <stdint.h>

volatile uint32_t sink[4];
static uint32_t from[4][64], to[4][64];

static void *copy_bytes(void *dst, const void *src, uint32_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n--) {
        *d++ = *s++;
        __asm__ volatile ("" ::: "memory");             /* keep the loop a loop / 루프 형태를 그대로 유지한다. */
    }
    return dst;
}

static void copy_blocks(uint32_t *dst, const uint32_t *src, uint32_t blocks)
{
    __asm__ volatile ("1: ldmia %1!, {r3, r4, r5, r6}\n stmia %0!, {r3, r4, r5, r6}\n subs %2, #1\n bne 1b"
                      : "+l" (dst), "+l" (src), "+l" (blocks) :: "r3", "r4", "r5", "r6", "cc", "memory");
}

void bench_memcpy_bytes(uint32_t core)
{
    for (;;)
        copy_bytes(to[core], from[core], sizeof to[0]);
}

void bench_memcpy_words(uint32_t core)
{
    for (;;)
        copy_blocks(to[core], from[core], sizeof to[0] / 16);
}

void bench_crc32(uint32_t core)
{
    const uint8_t *data = (const uint8_t *)from[core];
    for (;;) {
        uint32_t crc = 0xFFFFFFFFu;
        for (uint32_t i = 0; i < sizeof from[0]; i++) {
            crc ^= data[i];
            for (int bit = 0; bit < 8; bit++)
                crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320u : 0);
        }
        sink[core] = crc;
    }
}

void bench_straight(uint32_t core)                      /* no branch, no call for 256 instructions at a time
                                                         * 명령 256개씩 분기와 호출 없이 실행한다. */
{
    uint32_t a = core, b = 0x1234567, c = 0x89ABCDEF, d = 7;
    for (;;) {
        __asm__ volatile (".rept 32\n adds %0, %0, %1\n eors %1, %2\n lsls %3, %0, #3\n subs %2, %2, %3\n"
                          " mov r8, %1\n uxtb %3, %2\n orrs %1, %3\n adds %0, #13\n .endr"
                          : "+l" (a), "+l" (b), "+l" (c), "+l" (d) :: "r8", "cc");
        sink[core] = a;
    }
}

void bench_poll(uint32_t core)                          /* a driver that waits for a device / 장치를 기다리는 드라이버 */
{
    (void)core;
    for (;;)
        while (!(*(volatile uint32_t *)0x40002000 & 1))
            ;
}
