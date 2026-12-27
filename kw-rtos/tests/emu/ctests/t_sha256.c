/* SHA-256 (FIPS 180-4) of a few messages; the digests are printed in hex.
 * 메시지 몇 개의 SHA-256(FIPS 180-4) 다이제스트를 16진수로 출력한다. */
#include "out.h"

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

struct sha256 {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[64];
    unsigned used;
};

#define ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))

static void compress(struct sha256 *ctx, const uint8_t *p)
{
    uint32_t w[64], s[8];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3;
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10;
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    for (int i = 0; i < 8; i++)
        s[i] = ctx->state[i];
    for (int i = 0; i < 64; i++) {
        uint32_t e1 = ROR(s[4], 6) ^ ROR(s[4], 11) ^ ROR(s[4], 25);
        uint32_t ch = (s[4] & s[5]) ^ (~s[4] & s[6]);
        uint32_t t1 = s[7] + e1 + ch + K[i] + w[i];
        uint32_t e0 = ROR(s[0], 2) ^ ROR(s[0], 13) ^ ROR(s[0], 22);
        uint32_t maj = (s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]);
        s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1;
        s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + e0 + maj;
    }
    for (int i = 0; i < 8; i++)
        ctx->state[i] += s[i];
}

static void sha256_init(struct sha256 *ctx)
{
    static const uint32_t initial[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    for (int i = 0; i < 8; i++)
        ctx->state[i] = initial[i];
    ctx->length = 0;
    ctx->used = 0;
}

static NOINLINE void sha256_update(struct sha256 *ctx, const uint8_t *p, size_t n)
{
    ctx->length += n;
    while (n--) {
        ctx->block[ctx->used++] = *p++;
        if (ctx->used == 64) {
            compress(ctx, ctx->block);
            ctx->used = 0;
        }
    }
}

static NOINLINE void sha256_final(struct sha256 *ctx, uint8_t digest[32])
{
    uint64_t bits = ctx->length * 8;
    uint8_t pad = 0x80;
    sha256_update(ctx, &pad, 1);
    pad = 0;
    while (ctx->used != 56)
        sha256_update(ctx, &pad, 1);
    for (int i = 7; i >= 0; i--) {
        pad = (uint8_t)(bits >> (8 * i));
        sha256_update(ctx, &pad, 1);
    }
    for (int i = 0; i < 32; i++)
        digest[i] = (uint8_t)(ctx->state[i / 4] >> (24 - 8 * (i % 4)));
}

static void digest_of(const char *name, const uint8_t *p, size_t n, size_t piece)
{
    struct sha256 ctx;
    uint8_t digest[32];
    sha256_init(&ctx);
    for (size_t done = 0; done < n; done += piece)      /* fed in pieces to exercise the buffering
                                                         * 버퍼 동작을 시험하려고 나눠서 입력한다. */
        sha256_update(&ctx, p + done, n - done < piece ? n - done : piece);
    sha256_final(&ctx, digest);
    out_str(name);
    out_byte('=');
    for (int i = 0; i < 32; i += 4)
        out_hex((uint32_t)digest[i] << 24 | (uint32_t)digest[i + 1] << 16 | (uint32_t)digest[i + 2] << 8 | digest[i + 3]);
    out_byte('\n');
}

static uint8_t message[QUICK ? 300 : 2000];

int test_main(void)
{
    uint32_t seed = opaque(0x5EED5EED);
    for (size_t i = 0; i < sizeof(message); i++)
        message[i] = (uint8_t)(rnd(&seed) >> 7);
    digest_of("sha256('')", message, 0, 1);
    /* ba7816bf 8f01cfea 414140de 5dae2223 b00361a3 96177a9c b410ff61 f20015ad
     * 기댓값 ba7816bf 8f01cfea 414140de 5dae2223 b00361a3 96177a9c b410ff61 f20015ad */
    digest_of("sha256('abc')", (const uint8_t *)"abc", 3, 64);
    /* 248d6a61 d20638b8 e5c02693 0c3e6039 a33ce459 64ff2167 f6ecedd4 19db06c1
     * 기댓값 248d6a61 d20638b8 e5c02693 0c3e6039 a33ce459 64ff2167 f6ecedd4 19db06c1 */
    digest_of("sha256(56 bytes)", (const uint8_t *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, 7);
    digest_of("sha256(random)", message, sizeof(message), 61);
    digest_of("sha256(random, 1 short)", message, sizeof(message) - 1, 64);
    return 0;
}
