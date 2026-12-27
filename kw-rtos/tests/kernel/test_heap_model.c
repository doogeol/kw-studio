/* kw-rtos tests: the two engines of the heap against a second description of what they do. The model here is the list of all
 * blocks, free and in use, in the order of their addresses, made from the rules of doc/heap.md and without any function of
 * the engines. After every operation each header in the memory of the heap must be the one that the model names. That gives
 * what a test of the contents of blocks cannot see: which free block was taken, where it was cut, what was joined.
 *
 *  - test_every_order: all sequences of DEPTH operations on a heap of two small regions that touch, where nearly every block
 *    lies at the end of the memory;
 *  - test_layouts: random operations on LAYOUTS random sets of regions, with pointers that are no block among them.
 *
 * On the host and as Cortex-M3 firmware: the size of a header is that of a pointer in TLSF.
 * kw-rtos의 두 힙 구현을 동작 규칙에서 따로 만든 모델과 대조한다. 모델은 doc/heap.md의 규칙에 따라 구현 함수를 쓰지 않고 빈
 * 블록과 사용 중인 블록 전체를 주소순으로 나열한다. 연산마다 힙 메모리의 각 헤더가 모델과 같아야 한다. 블록 내용만으로 알 수
 * 없는 빈 블록 선택, 분할 위치, 병합 결과까지 확인한다. test_every_order에서는 작은 영역 두 개가 맞닿아 거의 모든 블록이
 * 메모리 끝에 있는 힙에서 DEPTH회 연산의 모든 순서를 시험한다. test_layouts에서는 무작위 영역 구성 LAYOUTS개에 블록을 가리키지
 * 않는 포인터도 섞어 임의의 연산을 적용한다. TLSF의 헤더 크기는 포인터 크기와 같으므로 호스트와 Cortex-M3 펌웨어에서 실행한다. */
#include "kw_test.h"
#include "heap_engines.h"

#ifndef DEPTH
#define DEPTH 5u
#endif
#ifndef LAYOUTS
#define LAYOUTS 4000u
#endif
#define STEPS 250u                      /* operations per layout / 배치별 연산 수 */

#define MOST_BLOCKS 420u
#define MOST_LIVE   150u
#define MOST_PARTS  8u
#define RAM_SIZE    16384u

struct block {
    uint32_t at, len;                   /* offset of the header in ram; bytes, header included
                                         * ram에서 헤더의 오프셋과 헤더를 포함한 바이트 수 */
    uint32_t n;                         /* bytes asked for; 0: free / 요청한 바이트 수이며 0이면 빈 블록이다 */
    uint32_t part;
    uint8_t mark;                       /* what the bytes hold, never 0 / 바이트에 담기는 값은 절대 0이 아니다 */
};
struct model {
    uint32_t count, live;
    struct block b[MOST_BLOCKS];
};

static uint8_t ram[RAM_SIZE] __attribute__((aligned(2048)));    /* the same alignments in every run / 매번 같은 정렬을 쓴다 */
static kw_heap_t heap;
static struct model now;
static const struct heap_engine *eng;
static int tlsf;                        /* the engine is TLSF / TLSF 구현을 사용한다 */
static uint32_t head, least;            /* bytes of a header and of the smallest block / 헤더와 최소 블록의 바이트 수 */
static uint32_t seed, done_ops, refused_near;
static uint8_t marks;

void heap_assert_failed(int line)
{
    printf("  assertion of third_party/tlsf/tlsf.c, line %d\n", line);
    exit(4);
}

static uint32_t rnd(uint32_t below)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % below;
}

static uint32_t up(uint32_t x, uint32_t to) { return (x + to - 1u) & ~(to - 1u); }

/* Bytes of the block for a request.
 * 요청에 필요한 블록의 바이트 수. */
static uint32_t length(uint32_t n)
{
    uint32_t len = up(n + head, 8);

    return len < least ? least : len;
}

/* TLSF: the number of the list for a block that holds `n` bytes: eight lists per doubling of the size.
 * TLSF에서 `n`바이트가 들어가는 블록의 목록 번호다. 크기가 두 배가 될 때마다 목록 8개를 쓴다. */
static uint32_t class_of(uint32_t n)
{
    uint32_t linear = 8u * (uint32_t)sizeof(void *), top;

    if (n < linear)
        return n / (uint32_t)sizeof(void *);
    top = 31u - (uint32_t)__builtin_clz(n);
    return (top - (uint32_t)__builtin_ctz(linear) + 1u) * 8u + (n >> (top - 3u)) - 8u;
}

/* The first list whose blocks all hold `n` bytes.
 * 모든 블록에 `n`바이트가 들어가는 첫 번째 목록. */
static uint32_t class_for(uint32_t n)
{
    if (n < 8u * (uint32_t)sizeof(void *))
        return class_of(n);
    return class_of(n + (1u << (28u - (uint32_t)__builtin_clz(n))) - 1u);
}

/* ---- the model
 * 모델 */
static void insert(uint32_t i, uint32_t at, uint32_t len, uint32_t part)
{
    CHECK(now.count < MOST_BLOCKS);
    memmove(&now.b[i + 1u], &now.b[i], (now.count - i) * sizeof(now.b[0]));
    now.count++;
    now.b[i] = (struct block){ at, len, 0, part, 0 };
}

static void drop(uint32_t i)
{
    now.count--;
    memmove(&now.b[i], &now.b[i + 1u], (now.count - i) * sizeof(now.b[0]));
}

static int touch(uint32_t i, uint32_t k) { return now.b[i].part == now.b[k].part && now.b[i].at + now.b[i].len == now.b[k].at; }

/* Join block i, which is free, with free neighbours.
 * 빈 블록 i를 양옆의 빈 블록과 합친다. */
static void join(uint32_t i)
{
    if (i + 1u < now.count && !now.b[i + 1u].n && touch(i, i + 1u)) {
        now.b[i].len += now.b[i + 1u].len;
        drop(i + 1u);
    }
    if (i && !now.b[i - 1u].n && touch(i - 1u, i)) {
        now.b[i - 1u].len += now.b[i].len;
        drop(i);
    }
}

/* Block i keeps `len` bytes, and the rest is free if it is large enough for a block.
 * 블록 i는 `len`바이트를 유지하고 나머지는 한 블록을 만들 수 있으면 해제한다. */
static void cut(uint32_t i, uint32_t len)
{
    if (now.b[i].len - len < least)
        return;
    insert(i + 1u, now.b[i].at + len, now.b[i].len - len, now.b[i].part);
    now.b[i].len = len;
    join(i + 1u);
}

static void put(uint32_t i, uint32_t n)
{
    now.b[i].n = n;
    now.b[i].mark = marks = (uint8_t)(marks % 255u + 1u);
    memset(ram + now.b[i].at + head, now.b[i].mark, n);
}

/* What is wrong, or 0.
 * 오류 내용 또는 0. */
static int compare(void)
{
    uint32_t i, k, used, free_bytes = 0;
    const struct block *b;

    for (i = 0; i < now.count; i++) {
        int behind_free = i && !now.b[i - 1u].n && touch(i - 1u, i);

        b = &now.b[i];
        if (tlsf) {
            const size_t *h = (const size_t *)(void *)(ram + b->at);

            if (h[0] != ((b->len - head) | (b->n ? 0u : 1u) | (behind_free ? 2u : 0u)))
                return __LINE__;
            if (behind_free) {                      /* the last word of the free block in front of it
                                                     * 바로 앞 빈 블록의 마지막 워드 */
                const struct block *f = &now.b[i - 1u];

                if (*(const size_t *)(void *)(ram + f->at + f->len - sizeof(size_t)) != (size_t)(uintptr_t)(ram + f->at) - sizeof(void *))
                    return __LINE__;
            }
        } else if (((const uint32_t *)(void *)(ram + b->at))[0] != b->len ||
                   ((const uint32_t *)(void *)(ram + b->at))[1] != (b->n ? 0xA110C8EDu : 0xF4EEB10Cu)) {
            return __LINE__;
        }
        if (!b->n)
            free_bytes += b->len;
        for (k = 0; k < b->n; k++)
            if (ram[b->at + head + k] != b->mark)
                return __LINE__;
    }
    if (heap.free_bytes != free_bytes)
        return __LINE__;
    if (eng->check(&heap, &used) || used != now.live)
        return __LINE__;
    return 0;
}

/* ---- operations: 0, or the line that found a mistake
 * 연산 결과는 0 또는 오류를 찾은 줄 번호다 */
/* The free block that TLSF may take for `n` bytes, by its list: the lowest one that is not empty from class_for() on.
 * -1: none.
 * TLSF가 `n`바이트용으로 선택할 수 있는 빈 블록을 목록으로 찾는다. class_for()부터 비어 있지 않은 가장 낮은 등급을 고른다.
 * 없으면 -1이다. */
static int lowest_class(uint32_t n)
{
    uint32_t i, c, from = class_for(n);
    int low = -1;

    for (i = 0; i < now.count; i++) {
        c = class_of(now.b[i].len - head);
        if (!now.b[i].n && c >= from && (low < 0 || c < (uint32_t)low))
            low = (int)c;
    }
    return low;
}

static int do_alloc(uint32_t n, uint32_t align)
{
    uint32_t len = length(n), i, gap = 0, own = 0, fits = 0;
    uint8_t *p = (uint8_t *)(align > 8u ? eng->aligned(&heap, align, n) : eng->alloc(&heap, n));
    int low = -1;

    if (tlsf) {
        low = lowest_class(align > 8u ? up(len - head + align + 4u * (uint32_t)sizeof(void *), align) : len - head);
        for (i = 0; i < now.count; i++)
            if (!now.b[i].n && class_of(now.b[i].len - head) == class_of(len - head)) {
                own++;
                fits += now.b[i].len >= len;
            }
        if (!p) {
            if (low >= 0 || (align <= 8u && fits && own <= 4u))
                return __LINE__;                        /* there was one / 하나가 있었다 */
            refused_near += fits != 0u;
            return 0;
        }
    }
    for (i = 0; i < now.count; i++) {                   /* the list: the first one that fits; TLSF: the one that it took
                                                         * 리스트는 처음으로 크기가 맞는 블록, TLSF는 실제로 선택한 블록이다 */
        const struct block *b = &now.b[i];
        uintptr_t data = (uintptr_t)ram + b->at + head;

        if (b->n)
            continue;
        if (tlsf) {
            if ((uintptr_t)p < data || (uintptr_t)p >= data + b->len)
                continue;
            gap = (uint32_t)((uintptr_t)p - data);
            break;
        }
        for (gap = 0; ((data + gap) & (align - 1u)) || (gap && gap < least); gap += 8u) { }
        if (gap + len <= b->len)
            break;
    }
    if (i == now.count)
        return p ? __LINE__ : 0;
    if (p != ram + now.b[i].at + head + gap || ((uintptr_t)p & (align - 1u)) || gap % 8u || (gap && gap < least) ||
        gap + len > now.b[i].len)
        return __LINE__;
    if (tlsf && (low >= 0 ? class_of(now.b[i].len - head) != (uint32_t)low : align > 8u))
        return __LINE__;
    if (gap) {
        insert(i + 1u, now.b[i].at + gap, now.b[i].len - gap, now.b[i].part);
        now.b[i].len = gap;
        i++;
    }
    put(i, n);
    now.live++;
    cut(i, len);
    return 0;
}

static int do_free(uint32_t i)
{
    if (eng->free(&heap, ram + now.b[i].at + head))
        return __LINE__;
    now.b[i].n = 0;
    now.live--;
    join(i);
    return 0;
}

static int do_resize(uint32_t i, uint32_t n)
{
    struct block *b = &now.b[i];
    uint32_t len = length(n), old = 0, more, keep = b->n < n ? b->n : n, k;
    int next = i + 1u < now.count && !b[1].n && touch(i, i + 1u), r, fits;

    fits = len <= b->len + (next ? b[1].len : 0u);
    r = eng->resize(&heap, ram + b->at + head, n, &old);
    if (r != !fits || old != b->len - head)
        return __LINE__;
    if (r)
        return old < n ? 0 : __LINE__;
    for (k = 0; k < keep; k++)
        if (ram[b->at + head + k] != b->mark)
            return __LINE__;
    put(i, n);
    if (len > b->len) {
        more = len - b->len;
        if (!tlsf && more < least)                      /* the list takes no less than a block
                                                         * 리스트는 적어도 한 블록을 사용한다 */
            more = least;
        if (tlsf || b[1].len - more < least) {
            b->len += b[1].len;
            drop(i + 1u);
        } else {
            b->len += more;
            b[1].at += more;
            b[1].len -= more;
        }
    }
    cut(i, len);
    return 0;
}

/* Something that is no block in use must be refused. The bytes in the heap are never those of a header by chance: the
 * marks are not 0, and what a block has left behind says that it is free.
 * 사용 중인 블록이 아니면 거부해야 한다. 표시가 0이 아니며 이전 블록의 흔적에는 비어 있다고 적혀 있어 힙의 바이트가 우연히
 * 유효한 헤더가 되지 않는다. */
static int do_wrong(void)
{
    const struct block *b = &now.b[rnd(now.count)];
    uint32_t at = b->at + head + (tlsf ? rnd(b->len) : rnd(b->len / 8u) * 8u), i, old;

    for (i = 0; i < now.count; i++)
        if (now.b[i].n && now.b[i].at + head == at)
            return 0;                                   /* it is one / 해당하는 블록이다 */
    if (!tlsf && at + 8u > now.b[now.count - 1u].at + now.b[now.count - 1u].len)
        return 0;
    return eng->free(&heap, ram + at) == -1 && eng->resize(&heap, ram + at, 8, &old) == -1 ? 0 : __LINE__;
}

/* ---- the heap
 * 힙 */
static void add_part(uint32_t part, uint32_t from, uint32_t size)
{
    uint32_t lo = up(from, 8), hi = (from + size) & ~7u, start;

    eng->add(&heap, ram + from, size);
    start = lo + (part ? tlsf ? (uint32_t)sizeof(struct kw_heap_region) : 16u : eng->overhead - (tlsf ? head : 0u));
    insert(now.count, start, hi - (tlsf ? head : 0u) - start, part);
}

static void begin(const struct heap_engine *e)
{
    eng = e;
    tlsf = e == &heap_tlsf;
    head = e->block;
    least = tlsf ? 4u * (uint32_t)sizeof(void *) : 16u;
    memset(&heap, 0, sizeof(heap));
    memset(ram, 0xC3, sizeof(ram));
    now.count = now.live = 0;
}

static int failed(const char *what, int line)
{
    if (line)
        printf("  %s: %s, line %d, after %u operations\n", eng->name, what, line, (unsigned)done_ops);
    CHECK(line == 0);
    return line;
}

/* ---- every sequence
 * 모든 순서 */
#define SMALL_RAM (4096u)
static struct { uint8_t ram[SMALL_RAM]; kw_heap_t heap; struct model model; } before[DEPTH];
static uint32_t small_end;

static void save(uint32_t d)
{
    memcpy(before[d].ram, ram, small_end);
    before[d].heap = heap;
    memcpy(&before[d].model, &now, offsetof(struct model, b) + now.count * sizeof(now.b[0]));
}

static void restore(uint32_t d)
{
    memcpy(ram, before[d].ram, small_end);
    heap = before[d].heap;
    memcpy(&now, &before[d].model, offsetof(struct model, b) + before[d].model.count * sizeof(now.b[0]));
}

static int every(uint32_t d)
{
    static const struct { uint8_t n, align; } get[] = { { 1, 8 }, { 13, 8 }, { 29, 8 }, { 60, 8 }, { 9, 16 }, { 20, 64 } };
    static const uint8_t other[] = { 5, 24, 50 };
    uint32_t op, i, k;
    int r;

    save(d);
    for (op = 0; op < sizeof(get) / sizeof(get[0]) + now.count * 4u; op++) {
        if (op < sizeof(get) / sizeof(get[0])) {
            r = do_alloc(get[op].n, get[op].align);
        } else {
            i = (op - (uint32_t)(sizeof(get) / sizeof(get[0]))) / 4u;
            k = (op - (uint32_t)(sizeof(get) / sizeof(get[0]))) % 4u;
            if (!now.b[i].n)
                continue;
            r = k < 3u ? do_resize(i, other[k]) : do_free(i);
        }
        done_ops++;
        if (!r)
            r = compare();
        if (r || (d + 1u < DEPTH && (r = every(d + 1u)) != 0))
            return r;
        restore(d);
    }
    return 0;
}

static void test_every_order(void)
{
    uint32_t e;

    for (e = 0; e < 2; e++) {
        begin(e ? &heap_tlsf : &heap_list);
        add_part(0, 5, eng->overhead + 163u);
        add_part(1, up(5 + eng->overhead + 156u, 8), 96);       /* it touches the first / 첫 번째 영역과 맞닿는다 */
        CHECK(now.b[0].at + now.b[0].len + 32u >= now.b[1].at);
        small_end = up(5 + eng->overhead + 156u, 8) + 104u;
        CHECK(small_end <= SMALL_RAM);
        marks = 0;
        if (failed("before the first operation", compare()) || failed("every sequence", every(0)))
            return;
    }
}

/* ---- random layouts
 * 무작위 배치 */
static uint32_t size_of_any_scale(uint32_t bits) { return 1u + rnd(1u << (1u + rnd(bits))); }

static int one_layout(void)
{
    uint32_t parts = 1u + rnd(MOST_PARTS), at = rnd(40), i, k, start, total, best, request, scale = 4u + rnd(8);
    struct block whole[MOST_PARTS];
    int r;

    for (i = 0; i < parts; i++) {
        uint32_t size = (i ? 0u : eng->overhead) + 64u + 7u + rnd(i % 3u ? 200u : 2000u);

        if (at + size > sizeof(ram))
            break;
        add_part(i, at, size);
        whole[i] = now.b[i];
        at += size + (rnd(3) ? rnd(70) : 0u);
        at = rnd(4) ? at : up(at, 8);
    }
    parts = i;
    total = heap.free_bytes;
    for (k = 0; k < STEPS; k++, done_ops++) {
        uint32_t what = rnd(16);

        start = rnd(now.count);
        for (i = start; !now.b[i].n && (i = (i + 1u) % now.count) != start; ) { }
        if (what < 8u || !now.b[i].n)
            r = now.live >= MOST_LIVE ? 0 : do_alloc(size_of_any_scale(scale), what < 2u ? 16u << rnd(7) : 8u);
        else if (what < 11u)
            r = do_resize(i, size_of_any_scale(scale));
        else if (what < 12u)
            r = do_wrong();
        else
            r = do_free(i);
        if (r || (r = compare()) != 0)
            return r;
        if (k % 16u == 15u) {                           /* the largest request is one that succeeds, and no larger one does
                                                         * 최대 요청은 성공하고 그보다 큰 요청은 모두 실패한다 */
            void *p, *q;

            (void)eng->largest(&heap, &request);
            q = eng->alloc(&heap, request + 1u);
            p = request ? eng->alloc(&heap, request) : &request;
            if (!p || q || (request && eng->free(&heap, p)))
                return __LINE__;
        }
    }
    while (now.live) {
        for (i = rnd(now.count); !now.b[i].n; i = (i + 1u) % now.count) { }
        if ((r = do_free(i)) != 0 || (r = compare()) != 0)
            return r;
    }
    if (heap.free_bytes != total || now.count != parts)
        return __LINE__;
    for (best = i = 0; i < parts; i++) {
        if (now.b[i].at != whole[i].at || now.b[i].len != whole[i].len)
            return __LINE__;
        best = whole[i].len > best ? whole[i].len : best;
    }
    return eng->largest(&heap, &request) == best - head ? 0 : __LINE__;
}

static void test_layouts(void)
{
    uint32_t round, e;

    for (e = 0; e < 2; e++)
        for (round = 1; round <= LAYOUTS; round++) {
            begin(e ? &heap_tlsf : &heap_list);
            seed = round * 2654435761u;
            if (failed("random", one_layout())) {
                printf("  layout %u\n", (unsigned)round);
                return;
            }
        }
    printf("(%u operations, TLSF refused %u that would have fitted) ", (unsigned)done_ops, (unsigned)refused_near);
}

KW_TESTS_BEGIN
    KW_TEST(test_every_order)
    KW_TEST(test_layouts)
KW_TESTS_END
