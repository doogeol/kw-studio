/* kw-rtos tests: the two engines of the heap get the same operations, millions of them, and are compared with a model: a
 * table of the blocks that should exist and what they should hold. On the host and as Cortex-M3 firmware: that a TLSF block
 * has 8k + 4 bytes is so on a 32-bit CPU only.
 *
 * OPERATIONS: number of random operations on each engine; CHECK_EVERY: the whole structure is checked after every so many. */
#include "kw_test.h"
#include "heap_engines.h"

#ifndef OPERATIONS
#define OPERATIONS 4000000u
#endif
#ifndef CHECK_EVERY
#define CHECK_EVERY 4u
#endif

static const struct heap_engine *const engines[2] = { &heap_list, &heap_tlsf };

/* Regions of all sizes and at all distances; gap 0: it touches the one before. `at` of the first is odd. */
static const struct { uint16_t gap, size; } part[] = {
    { 3, 8192 }, { 255, 1024 }, { 0, 512 }, { 61, 96 }, { 128, 20001 }, { 0, 2048 }, { 41, 256 }, { 17, 4097 }
};
#define NPART (sizeof(part) / sizeof(part[0]))
static uint8_t ram[2][37000 + 2048] __attribute__((aligned(8)));
static kw_heap_t heap[2];

/* The model. */
#define SLOTS 200u
static struct { uint8_t *p; uint32_t n; } slot[2][SLOTS];
static uint32_t live[2], seed;
static uint32_t done_ops, refused[2], refused_alone[2], refused_wrongly;

void heap_assert_failed(int line)
{
    printf("  assertion of third_party/tlsf/tlsf.c, line %d\n", line);
    exit(4);
}

static uint32_t rnd(void) { return (seed = seed * 1664525u + 1013904223u) >> 8; }

/* What a block holds: a byte that depends on the slot and the place. */
static void fill(uint8_t *p, uint32_t from, uint32_t to, uint32_t s)
{
    for (; from < to; from++)
        p[from] = (uint8_t)(s * 7u + from);
}

static int same(const uint8_t *p, uint32_t n, uint32_t s)
{
    while (n--)
        if (p[n] != (uint8_t)(s * 7u + n))
            return 0;
    return 1;
}

static void setup(int e)
{
    uint32_t i, at = 0, size;

    memset(&heap[e], 0, sizeof(heap[e]));
    memset(ram[e], 0xC3, sizeof(ram[e]));
    memset(slot[e], 0, sizeof(slot[e]));
    live[e] = 0;
    for (i = 0; i < NPART; i++) {
        at += part[i].gap;
        size = part[i].size + (i ? 0u : engines[e]->overhead);
        CHECK(at + size <= sizeof(ram[e]));
        engines[e]->add(&heap[e], &ram[e][at], size);
        at += size;
    }
}

/* The block of n bytes at p is good: it is the slot's now. */
static void give(int e, uint32_t s, uint8_t *p, uint32_t n, uint32_t align)
{
    if (((uintptr_t)p & (align - 1u)) || p < ram[e] || p + n > ram[e] + sizeof(ram[e]))
        CHECK(!"alignment and place of a block");
    slot[e][s].p = p;
    slot[e][s].n = n;
}

/* A refusal is right if the request is larger than what the engine calls its largest one: that is the largest free block with
 * the list, and with TLSF at least the lower end of its class. A block with an alignment needs room for that, and TLSF then
 * takes one of a higher class. */
static void judge(int e, uint32_t n, uint32_t room)
{
    uint32_t request, block = engines[e]->largest(&heap[e], &request);

    refused[e]++;
    if (request > block || request + block / 8u + 8u < block)
        refused_wrongly++;
    if (n + room + (room ? (n + room) / 8u + 8u : 0u) <= request)
        refused_wrongly++;
}

static void step(uint32_t largest)
{
    uint32_t k = rnd(), s = k % SLOTS, what = (k >> 8) % 16u, n, align = 16u << (rnd() % 5u), old, i, used;
    int e, r, got[2] = { 1, 1 };
    uint8_t *p;

    n = 1u + ((k >> 12) & 1u ? rnd() % 64u : rnd() % largest);
    for (e = 0; e < 2; e++) {
        const struct heap_engine *g = engines[e];

        p = slot[e][s].p;
        if (p && what < 11u) {                                  /* free */
            if (!same(p, slot[e][s].n, s) || g->free(&heap[e], p))
                CHECK(!"contents and free");
            slot[e][s].p = NULL;
            live[e]--;
        } else if (p) {                                         /* another size where it is, or not */
            old = 0;
            r = g->resize(&heap[e], p, n, &old);
            if (r < 0 || old < slot[e][s].n || (r > 0 && old >= n))
                CHECK(!"result of a resize");
            i = n < slot[e][s].n ? n : slot[e][s].n;
            if (!r) {
                if (!same(p, i, s))
                    CHECK(!"contents after a resize");
                fill(p, i, n, s);
                give(e, s, p, n, 8);
            }
        } else {                                                /* allocate, one in eight with an alignment */
            if (what % 8u != 3u)
                align = 8;
            p = (uint8_t *)(align > 8u ? g->aligned(&heap[e], align, n) : g->alloc(&heap[e], n));
            got[e] = p != NULL;
            if (p) {
                give(e, s, p, n, align);
                fill(p, 0, n, s);
                live[e]++;
            } else {
                judge(e, n, align > 8u ? 2u * align + 40u : 0u);
            }
        }
    }
    refused_alone[0] += !got[0] && got[1];
    refused_alone[1] += got[0] && !got[1];
    if (done_ops++ % CHECK_EVERY == 0u)
        for (e = 0; e < 2; e++) {
            r = engines[e]->check(&heap[e], &used);
            if (r || used != live[e])
                printf("  %s: mistake %d, %u blocks for %u\n", engines[e]->name, r, (unsigned)used, (unsigned)live[e]);
            CHECK(r == 0 && used == live[e]);
        }
}

static void test_random(void)
{
    static const uint16_t largest[] = { 400, 3000, 40, 1000, 6000 };
    uint32_t round, i, used, total[2], most[2], request, block;
    int e;

    for (e = 0; e < 2; e++) {
        setup(e);
        total[e] = heap[e].free_bytes;
        most[e] = engines[e]->largest(&heap[e], &request);
        CHECK(most[e] > 19900u && most[e] == request);
    }
    for (round = 0; done_ops < OPERATIONS; round++) {
        seed = 12345u + round;
        for (i = 0; i < 40000u && done_ops < OPERATIONS; i++)
            step(largest[round % 5u]);
        for (e = 0; e < 2; e++) {                               /* everything back: each region is one block again */
            for (i = 0; i < SLOTS; i++)
                if (slot[e][i].p) {
                    CHECK(same(slot[e][i].p, slot[e][i].n, i));
                    CHECK(engines[e]->free(&heap[e], slot[e][i].p) == 0);
                    slot[e][i].p = NULL;
                }
            live[e] = 0;
            CHECK(engines[e]->check(&heap[e], &used) == 0 && used == 0u);
            CHECK(heap[e].free_bytes == total[e]);
            block = engines[e]->largest(&heap[e], &request);
            CHECK(block == request && block == most[e]);
        }
    }
    printf("(%u operations, refused: list %u, TLSF %u; by one alone: %u, %u) ", (unsigned)done_ops, (unsigned)refused[0],
           (unsigned)refused[1], (unsigned)refused_alone[0], (unsigned)refused_alone[1]);
    CHECK(refused_wrongly == 0u);
    CHECK(refused[0] > 0u && refused[1] > 0u);
}

/* Fill with small blocks, then free them in an order that leaves holes: every byte comes back in one block per region. */
static void test_holes(void)
{
    static void *held[2600];
    uint32_t n, i, k, total, request, used;
    int e;

    for (e = 0; e < 2; e++) {
        setup(e);
        total = heap[e].free_bytes;
        for (n = 0; n < sizeof(held) / sizeof(held[0]) && (held[n] = engines[e]->alloc(&heap[e], 1u + n % 9u)) != NULL; n++) { }
        CHECK(n > 800u && n < sizeof(held) / sizeof(held[0]));
        CHECK(heap[e].free_bytes == 0u);
        for (k = 0; k < 7u; k++)
            for (i = k * 3u % 7u; i < n; i += 7u)
                CHECK(engines[e]->free(&heap[e], held[i]) == 0);
        CHECK(heap[e].free_bytes == total);
        CHECK(engines[e]->check(&heap[e], &used) == 0 && used == 0u);
        CHECK(engines[e]->largest(&heap[e], &request) == request);
    }
}

/* Every size from 1 byte to the largest, each alone in the heap: exactly the sizes up to the largest request succeed. */
static void test_every_size(void)
{
    uint32_t n, request, wrong, total;
    uint8_t *p;
    int e;

    for (e = 0; e < 2; e++) {
        memset(&heap[e], 0, sizeof(heap[e]));
        engines[e]->add(&heap[e], ram[e] + 1, 3000u + engines[e]->overhead);
        total = heap[e].free_bytes;
        (void)engines[e]->largest(&heap[e], &request);
        CHECK(request == total - engines[e]->block);
        for (n = 1, wrong = 0; n < request + 20u; n++) {
            p = (uint8_t *)engines[e]->alloc(&heap[e], n);
            wrong += (p != NULL) != (n <= request);
            if (p) {
                memset(p, 0xFF, n);
                wrong += ((uintptr_t)p & 7u) || engines[e]->free(&heap[e], p) || heap[e].free_bytes != total;
            }
        }
        CHECK(wrong == 0u);
    }
}

KW_TESTS_BEGIN
    KW_TEST(test_every_size)
    KW_TEST(test_holes)
    KW_TEST(test_random)
KW_TESTS_END
