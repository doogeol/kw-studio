/* Checksums over a pseudo-random buffer: CRC-32 (bit by bit and by table), CRC-16/CCITT, Adler-32, Fletcher-16.
 * 의사 난수로 채운 버퍼의 체크섬을 계산한다. CRC-32(비트별 및 테이블 방식), CRC-16/CCITT, Adler-32, Fletcher-16을 쓴다. */
#include "out.h"

#define SIZE (QUICK ? 1024 : 6000)
static uint8_t buffer[SIZE];
static uint32_t table[256];

static NOINLINE uint32_t crc32_bitwise(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFF;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = crc & 1 ? crc >> 1 ^ 0xEDB88320 : crc >> 1;
    }
    return ~crc;
}

static NOINLINE void crc32_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1;
        table[i] = c;
    }
}

static NOINLINE uint32_t crc32_table(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFF;
    while (n--)
        crc = table[(crc ^ *p++) & 0xFF] ^ crc >> 8;
    return ~crc;
}

static NOINLINE uint16_t crc16_ccitt(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= (uint16_t)(*p++ << 8);
        for (int k = 0; k < 8; k++)
            crc = (uint16_t)(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
    }
    return crc;
}

static NOINLINE uint32_t adler32(const uint8_t *p, size_t n)
{
    uint32_t a = 1, b = 0;
    while (n--) {
        a = (a + *p++) % 65521;
        b = (b + a) % 65521;
    }
    return b << 16 | a;
}

static NOINLINE uint16_t fletcher16(const uint8_t *p, size_t n)
{
    uint16_t a = 0, b = 0;
    while (n--) {
        a = (uint16_t)((a + *p++) % 255);
        b = (uint16_t)((b + a) % 255);
    }
    return (uint16_t)(b << 8 | a);
}

int test_main(void)
{
    static const char check[] = "123456789";
    uint32_t seed = opaque(0xC0FFEE11);
    for (int i = 0; i < SIZE; i++)
        buffer[i] = (uint8_t)(rnd(&seed) >> 11);
    crc32_init();
    out_kv("crc32(check)", crc32_bitwise((const uint8_t *)check, 9));       /* cbf43926 / 기댓값 cbf43926 */
    out_kv("crc32t(check)", crc32_table((const uint8_t *)check, 9));
    out_kv("crc16(check)", crc16_ccitt((const uint8_t *)check, 9));         /* 29b1 / 기댓값 29b1 */
    out_kv("adler(check)", adler32((const uint8_t *)check, 9));
    out_kv("crc32(buffer)", crc32_bitwise(buffer, SIZE));
    out_kv("crc32t(buffer)", crc32_table(buffer, SIZE));
    out_kv("crc32t(odd)", crc32_table(buffer + 3, SIZE - 7));
    out_kv("crc16(buffer)", crc16_ccitt(buffer, SIZE));
    out_kv("adler(buffer)", adler32(buffer, SIZE));
    out_kv("fletcher(buffer)", fletcher16(buffer, SIZE));
    out_kv("table[255]", table[255]);
    return crc32_bitwise(buffer, SIZE) == crc32_table(buffer, SIZE) ? 0 : 1;
}
