/* kw-rtos: CRC-32, bit by bit (kw/crc.h).
 * kw-rtos에서 비트 단위로 계산하는 CRC-32다(kw/crc.h). */
#include <kw/crc.h>

uint32_t kw_crc32(uint32_t crc, const void *data, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    int k;

    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
