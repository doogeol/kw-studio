/* kw-bl1: CRC-32 over a range of RAM, for headers, payloads and the information block.
 * kw-bl1에서 헤더, 페이로드, 정보 블록을 위해 RAM 구간의 CRC-32를 계산한다. */
#include <kw/bl1.h>

/* CRC-32 of i << 4 for the reflected polynomial 0xEDB88320: half a byte per step, 64 bytes of table.
 * 비트 순서를 뒤집은 다항식 0xEDB88320으로 구한 i << 4의 CRC-32다. 단계마다 반 바이트씩 처리하고 표는 64바이트다. */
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
            kw_wdt_feed();              /* every 4 KiB / 4 KiB마다 */
        c ^= *b++;
        c = crc_tab[c & 15u] ^ (c >> 4);
        c = crc_tab[c & 15u] ^ (c >> 4);
    }
    return ~c;
}
