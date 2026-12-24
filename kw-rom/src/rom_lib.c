/* kw-rom: CRC-32, delay, and the memcpy that the compiler may call. The ROM links no library: a missing helper is a link
 * error, which also keeps divisions and 64-bit arithmetic out. */
#include "rom.h"

/* Entry i = the usual 256-entry table at i << 4. Half a byte per step: 25 cycles per byte on a Cortex-M0, against 90
 * for the bitwise form, at the price of 76 bytes. */
static const uint32_t crc_tab[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t rom_crc32(const void *p, uint32_t len)
{
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;

    while (len--) {
        if (!(len & 0xFFFu))
            chip_wdt_kick();            /* every 4 KiB: 13 to 17 ms at 8 MHz, by the cost of the hook */
        c ^= *b++;
        c = crc_tab[c & 15u] ^ (c >> 4);
        c = crc_tab[c & 15u] ^ (c >> 4);
    }
    return ~c;
}

void rom_delay_ms(uint32_t ms)
{
    volatile uint32_t n;

    for (; ms; ms--) {
        chip_wdt_kick();
        for (n = KW_LOOPS_PER_MS; n; n--)
            ;
    }
}

#ifndef KW_HOST_TEST
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    while (n--)
        *d++ = *s++;
    return dst;
}
#endif
