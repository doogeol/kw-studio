/* kw_crc32(): published vectors, pieces, alignment, the constant that every checked file ends in.
 * kw_crc32()에 대해 공개된 벡터, 나눠 처리하기, 정렬, 검사를 거친 모든 파일 끝의 상수를 확인한다. */
#include <kw/crc.h>
#include "kw_test.h"

/* Check value of CRC-32/ISO-HDLC, and zlib.crc32() of the other texts.
 * CRC-32/ISO-HDLC의 검사값과 다른 텍스트에 대한 zlib.crc32() 값 */
static void test_crc_vectors(void)
{
    static const uint8_t zeros[32];
    uint8_t all[256];
    unsigned i;

    for (i = 0; i < sizeof(all); i++)
        all[i] = (uint8_t)i;
    CHECK(kw_crc32(0, "123456789", 9) == 0xCBF43926u);
    CHECK(kw_crc32(0, "a", 1) == 0xE8B7BE43u);
    CHECK(kw_crc32(0, zeros, sizeof(zeros)) == 0x190A55ADu);
    CHECK(kw_crc32(0, all, sizeof(all)) == 0x29058C73u);
    CHECK(kw_crc32(0, NULL, 0) == 0);
    CHECK(kw_crc32(0x12345678u, NULL, 0) == 0x12345678u);
}

static void test_crc_pieces(void)
{
    static const char text[] = "a file that arrives in pieces of any length";
    const uint32_t len = sizeof(text) - 1, whole = kw_crc32(0, text, len);
    uint32_t cut, crc;

    for (cut = 0; cut <= len; cut++) {
        crc = kw_crc32(0, text, cut);
        CHECK(kw_crc32(crc, text + cut, len - cut) == whole);
    }
    for (crc = 0, cut = 0; cut < len; cut++)
        crc = kw_crc32(crc, text + cut, 1);
    CHECK(crc == whole);
}

static void test_crc_trailer(void)
{
    uint8_t file[64 + 4 + 3];
    uint32_t len, crc, start, i;

    for (start = 0; start < 4; start++) {           /* the buffer need not be aligned / 버퍼 정렬은 필요 없다. */
        for (len = 0; len <= 64; len++) {
            for (i = 0; i < len; i++)
                file[start + i] = (uint8_t)(i * 37 + len);
            crc = kw_crc32(0, file + start, len);
            for (i = 0; i < 4; i++)
                file[start + len + i] = (uint8_t)(crc >> (8 * i));
            CHECK(kw_crc32(0, file + start, len + 4) == 0x2144DF1Cu);
            file[start + len / 2] ^= 0x10;
            CHECK(kw_crc32(0, file + start, len + 4) != 0x2144DF1Cu);
        }
    }
}

KW_TESTS_BEGIN
    KW_TEST(test_crc_vectors)
    KW_TEST(test_crc_pieces)
    KW_TEST(test_crc_trailer)
KW_TESTS_END
