/* kw-rom: CRC-32 of the boot contract, clause 1.
 * kw-rom의 부팅 규약 1절 CRC-32다. */
#include <kw/rom.h>

/* Entry i = the usual 256-entry table at i << 4. Half a byte per step: 25 cycles per byte on a Cortex-M0, against 90
 * for the bitwise form, at the price of 76 bytes.
 * 항목 i는 일반적인 256항목 테이블의 i << 4 위치 값이다. 한 단계에 반 바이트씩 처리한다. Cortex-M0에서 비트 단위 방식은
 * 바이트당 90사이클, 이 방식은 25사이클이며 76바이트가 더 든다. */
static const uint32_t crc_tab[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu, 0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t kw_crc32(const void *p, uint32_t len)
{
    const uint8_t *b = p;
    uint32_t c = 0xFFFFFFFFu;

    while (len--) {
        if (!(len & 0xFFFu))
            kw_wdt_feed();            /* every 4 KiB: 13 to 17 ms at 8 MHz, by the cost of the hook
                                       * 4 KiB마다 호출한다. 8 MHz에서 훅 비용에 따라 13~17 ms다. */
        c ^= *b++;
        c = crc_tab[c & 15u] ^ (c >> 4);
        c = crc_tab[c & 15u] ^ (c >> 4);
    }
    return ~c;
}
