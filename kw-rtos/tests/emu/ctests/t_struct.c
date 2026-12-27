/* Structures: copies, arguments and results by value, nesting, unions and bit-fields.
 * 구조체 복사, 값으로 인수 및 결과 전달, 중첩, 공용체, 비트 필드를 다룬다. */
#include "out.h"

struct small { uint8_t a; uint16_t b; };                    /* returned in r0 / r0으로 반환한다. */
struct pair { uint32_t x, y; };                             /* two words / 두 워드 */
struct big { uint32_t id; uint8_t bytes[13]; uint16_t h; uint64_t wide; int32_t tail[5]; };
struct outer { struct small s; struct pair p[3]; struct big b; uint8_t last; };

union view { uint32_t word; uint16_t half[2]; uint8_t byte[4]; };

struct fields {
    unsigned int a : 1;
    unsigned int b : 3;
    signed int c : 5;
    unsigned int d : 7;
    signed int e : 12;
    unsigned int f : 4;
    uint8_t plain;
    signed int g : 9;
    unsigned int h : 23;
};

static NOINLINE struct small make_small(uint32_t v)
{
    struct small s = { (uint8_t)v, (uint16_t)(v >> 8) };
    return s;
}

static NOINLINE struct pair swap(struct pair p)
{
    struct pair r = { p.y, p.x + 1 };
    return r;
}

static NOINLINE struct big make_big(uint32_t seed)
{
    struct big b;
    b.id = seed;
    for (int i = 0; i < 13; i++)
        b.bytes[i] = (uint8_t)(seed >> (i % 4 * 8)) + (uint8_t)i;
    b.h = (uint16_t)(seed * 3);
    b.wide = (uint64_t)seed << 28 | 0xF;
    for (int i = 0; i < 5; i++)
        b.tail[i] = (int32_t)(seed ^ (uint32_t)i << 30) >> i;
    return b;
}

static NOINLINE uint32_t hash_big(struct big b, uint32_t h)     /* by value: copied on the stack
                                                                 * 값으로 전달하므로 스택에 복사한다. */
{
    h = mix(h, b.id);
    for (int i = 0; i < 13; i++)
        h = mix(h, b.bytes[i]);
    h = mix64(mix(h, b.h), b.wide);
    for (int i = 0; i < 5; i++)
        h = mix(h, (uint32_t)b.tail[i]);
    b.id = 0;                               /* must not reach the caller's copy / 호출자의 사본에는 영향을 주면 안 된다. */
    return h;
}

static NOINLINE uint32_t many(struct pair a, struct small s, struct pair b, uint64_t w, struct small t, uint8_t z)
{
    return a.x + 2 * a.y + 3 * s.a + 5 * s.b + 7 * b.x + 11 * b.y + 13 * (uint32_t)w + 17 * (uint32_t)(w >> 32) +
           19 * t.a + 23 * t.b + 29 * z;
}

static NOINLINE void fill_outer(struct outer *o, uint32_t seed)
{
    o->s = make_small(seed);
    for (int i = 0; i < 3; i++) {
        o->p[i].x = seed + (uint32_t)i;
        o->p[i].y = seed * (uint32_t)(i + 2);
    }
    o->b = make_big(~seed);
    o->last = (uint8_t)(seed >> 3);
}

static NOINLINE uint32_t hash_outer(const struct outer *o)
{
    uint32_t h = mix(mix(7, o->s.a), o->s.b);
    for (int i = 0; i < 3; i++)
        h = mix(mix(h, o->p[i].x), o->p[i].y);
    return mix(hash_big(o->b, h), o->last);
}

static NOINLINE uint32_t bitfields(uint32_t seed)
{
    struct fields f = { 0 };
    uint32_t h = 0;
    for (int i = 0; i < 40; i++) {
        uint32_t r = rnd(&seed);
        f.a = r & 1;
        f.b = (r >> 1) & 7;
        f.c = (int)((r >> 4) & 31) - 16;
        f.d += r >> 9;
        f.e = (int)(r >> 16 & 0xFFF) - 2048;
        f.f ^= r >> 28;
        f.plain = (uint8_t)(f.plain + f.b);
        f.g -= 7;
        f.h = f.h * 3 + (r & 0xFF);
        h = mix(h, f.a + 2u * f.b + 16u * (uint32_t)f.c + f.d);
        h = mix(h, (uint32_t)f.e * 16u + f.f);
        h = mix(h, (uint32_t)f.g ^ (uint32_t)f.h << 9 ^ f.plain);
    }
    return h;
}

int test_main(void)
{
    struct small s = make_small(opaque(0xABCDEF12));
    out_kv("small", (uint32_t)s.a << 16 | s.b);
    struct pair p = { opaque(1), opaque(2) };
    for (int i = 0; i < 5; i++)
        p = swap(p);
    out_kv("pair", p.x << 16 | p.y);

    struct big b = make_big(opaque(0x13572468)), copy = b;
    uint32_t h = hash_big(b, 1);
    out_kv("big", h);
    out_kv("big.id kept", b.id);
    copy.tail[4]++;
    out_kv("copy differs", hash_big(copy, 1) != h);
    out_kv("many", many(p, s, swap(p), opaque64(0x1111111122222222), make_small(0x7788), 9));

    static struct outer table[4];
    struct outer local;
    for (uint32_t i = 0; i < 4; i++)
        fill_outer(&table[i], opaque(i * 0x9E3779B9 + 1));
    local = table[2];
    table[2] = table[0];
    table[0] = local;
    for (h = 0, p.x = 0; p.x < 4; p.x++)
        h = mix(h, hash_outer(&table[p.x]));
    out_kv("outer", h);

    union view v;
    v.word = opaque(0x11223344);
    out_kv("union", (uint32_t)v.byte[0] << 24 | (uint32_t)v.byte[3] << 16 | v.half[1]);
    v.half[0] = 0xBEEF;
    v.byte[3] = 0x7F;
    out_kv("union2", v.word);
    out_kv("bitfields", bitfields(opaque(0xB17F1E1D)));
    return 0;
}
