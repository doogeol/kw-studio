/* Small numeric kernels: fixed-point filter and matrix, CRC-32 by bits, XTEA, a decimal conversion.
 * 작은 수치 연산 코드다. 고정소수점 필터와 행렬, 비트 단위 CRC-32, XTEA, 10진수 변환을 다룬다. */
#include "out.h"

static NOINLINE uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t c = ~0u;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c;
}

static NOINLINE void xtea(uint32_t v[2], const uint32_t key[4])
{
    uint32_t a = v[0], b = v[1], sum = 0;
    for (int i = 0; i < 32; i++) {
        a += ((b << 4 ^ b >> 5) + b) ^ (sum + key[sum & 3]);
        sum += 0x9E3779B9u;
        b += ((a << 4 ^ a >> 5) + a) ^ (sum + key[sum >> 11 & 3]);
    }
    v[0] = a;
    v[1] = b;
}

static NOINLINE int32_t filter(const int16_t *x, const int16_t *k, int n)
{
    int64_t sum = 1 << 14;
    for (int i = 0; i < n; i++)
        sum += (int32_t)x[i] * k[n - 1 - i];
    sum >>= 15;
    return sum > 32767 ? 32767 : sum < -32768 ? -32768 : (int32_t)sum;
}

static NOINLINE void product(int32_t r[4][4], int32_t a[4][4], int32_t b[4][4])
{
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            int32_t sum = 0;
            for (int k = 0; k < 4; k++)
                sum += a[i][k] * b[k][j];
            r[i][j] = sum;
        }
}

int test_main(void)
{
    static int16_t x[80], k[16];
    static uint8_t text[64];
    int32_t a[4][4], b[4][4], r[4][4];
    uint32_t s = 5, v[2] = {1, 2}, h = 0;
    const uint32_t key[4] = {3, 5, 0x80000007u, 11};
    for (int i = 0; i < 80; i++)
        x[i] = (int16_t)rnd(&s), k[i % 16] = (int16_t)(rnd(&s) >> 16), text[i % 64] = (uint8_t)rnd(&s);
    for (int i = 0; i < (QUICK ? 3 : 20); i++) {
        xtea(v, key);
        h = mix(mix(h, v[0]), v[1]);
        h = mix(h, crc32(text, (size_t)i * 3));
        h = mix(h, (uint32_t)filter(x + i, k, 16));
        for (int j = 0; j < 16; j++)
            a[j / 4][j % 4] = (int32_t)rnd(&s) >> 12, b[j % 4][j / 4] = (int32_t)rnd(&s) >> 20;
        product(r, a, b);
        for (int j = 0; j < 16; j++)
            h = mix(h, (uint32_t)r[j / 4][j % 4]);
        out_dec((int32_t)h);
        out_byte('\n');
    }
    out_kv("kernels", h);
    return 3;
}
