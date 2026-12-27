/* kw-rtos tests: the heap with several regions, with either engine (KW_CFG_HEAP_TLSF), and the system heap over pieces
 * that this file names in place of the build. On the host and as firmware.
 * kw-rtos의 다중 영역 힙을 두 구현(KW_CFG_HEAP_TLSF)으로 시험한다. 빌드 대신 이 파일에서 지정한 여러 영역에 걸친 시스템 힙도
 * 시험한다. 호스트와 펌웨어에서 실행한다. */
#include "kw_test_pool.h"
#include "kw_internal.h"

#define ELEMENTS(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))
/* What a free block has more than its largest request.
 * 빈 블록 크기에서 최대 요청 크기를 뺀 값. */
#define HEADER ((uint32_t)(KW_CFG_HEAP_TLSF ? sizeof(void *) : 8u))
/* Bytes that the smallest block takes, administration included.
 * 관리 영역을 포함해 가장 작은 블록이 차지하는 바이트 수. */
#define SMALLEST (KW_CFG_HEAP_TLSF && sizeof(void *) == 8u ? 32u : 16u)

/* ---- the memory: regions of odd sizes at odd addresses
 * 홀수 주소에 홀수 크기의 메모리 영역을 둔다 */
/* `at`: offset in ram; `size`: bytes that are handed over. Region 3 follows region 2 without a gap.
 * `at`은 ram 안의 오프셋이고 `size`는 넘겨주는 바이트 수다. 영역 3은 영역 2 바로 뒤에 붙는다. */
static const struct { uint16_t at, size; } part[] = {
    { 0, 6000 }, { 6003, 256 }, { 6400, 1000 }, { 7400, 520 }, { 8001, 2047 }, { 10104, 64 }, { 10180, 100 }
};
static uint8_t ram[12000 + KW_HEAP_OVERHEAD] __attribute__((aligned(16)));
static kw_heap_t heap;
#define MORE KW_HEAP_OVERHEAD                   /* the first region has room for the table of the engine
                                                 * 첫 영역에 힙 구현의 표를 넣을 공간이 있다 */

static volatile int fatal_codes[4];

/* Codes that a test does not count end the run (as firmware: tests/target/qemu/suite.c).
 * 테스트가 세지 않는 코드가 나오면 실행을 끝낸다(펌웨어에서는 tests/target/qemu/suite.c 참조). */
#ifdef SUITE_H
int suite_fatal(int code)
{
    fatal_codes[3] += code == 3;
    return code == 3;
}
#else
void kw_fatal_hook(int code, kw_thread_t *thread)
{
    (void)thread;
    if (code != 3) {
        printf("kw_fatal_hook(%d)\n", code);
        exit(3);
    }
    (void)__atomic_add_fetch(&fatal_codes[code], 1, __ATOMIC_RELAXED);
}
#endif

static uint8_t *part_at(uint32_t i) { return ram + part[i].at + (i ? MORE : 0u); }
static uint32_t part_size(uint32_t i) { return part[i].size + (i ? 0u : MORE); }

/* Bytes between the first and the last multiple of 8 of a part.
 * 각 부분의 첫 8의 배수와 마지막 8의 배수 사이의 바이트 수. */
static uint32_t whole(const uint8_t *mem, uint32_t size)
{
    return (uint32_t)((((uintptr_t)mem + size) & ~(uintptr_t)7) - (((uintptr_t)mem + 7u) & ~(uintptr_t)7));
}

static void add_all(uint32_t from)
{
    uint32_t i;

    for (i = from; i < ELEMENTS(part); i++)
        CHECK(kw_heap_add(&heap, part_at(i), part_size(i)) == KW_OK);
}

/* The region that all of [p, p + n) lies in, or -1.
 * [p, p + n) 전체가 들어가는 영역을 반환하고 없으면 -1을 반환한다. */
static int region_of(const void *p, uint32_t n)
{
    struct kw_heap_info info;
    uint32_t i;

    for (i = 0; kw_heap_info(&heap, i, &info) == KW_OK; i++)
        if ((uintptr_t)p >= info.base && (uintptr_t)p + n <= info.base + info.size)
            return (int)i;
    return -1;
}

/* ---- regions
 * 영역 */
static void test_regions(void)
{
    struct kw_heap_info all, one;
    uint32_t i, sum = 0, free_sum = 0, total;
    uint8_t *p;

    CHECK(kw_heap_overhead() == KW_HEAP_OVERHEAD);
    CHECK(kw_heap_init(NULL, ram, sizeof(ram)) == KW_EINVAL);
    CHECK(kw_heap_init(&heap, ram, 0) == KW_EINVAL);
    CHECK(kw_heap_init(&heap, NULL, 100) == KW_EINVAL);
    CHECK(kw_heap_init(&heap, ram, KW_HEAP_OVERHEAD + 24u) == KW_EINVAL);
    CHECK(kw_heap_init(&heap, ram, KW_HEAP_OVERHEAD + KW_HEAP_REGION_MIN) == KW_OK);

    /* A heap without memory: nothing to have, nothing to free.
     * 메모리 없는 힙에서는 할당할 것도 해제할 것도 없다. */
    CHECK(kw_heap_init(&heap, NULL, 0) == KW_OK);
    CHECK(heap.free_bytes == 0);
    CHECK(kw_heap_alloc(&heap, 1, KW_NO_WAIT) == NULL);
    CHECK(kw_heap_alloc(&heap, 1, 2) == NULL);
    CHECK(kw_heap_alloc_aligned(&heap, 64, 1) == NULL);
    CHECK(kw_heap_info(&heap, 0, &one) == KW_EINVAL);
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &all) == KW_EINVAL);

    add_all(0);
    total = heap.free_bytes;
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &all) == KW_OK);
    for (i = 0; i < ELEMENTS(part); i++) {
        uintptr_t base = ((uintptr_t)part_at(i) + 7u) & ~(uintptr_t)7;

        CHECK(kw_heap_info(&heap, i, &one) == KW_OK);
        CHECK(one.base == base);
        CHECK(one.size == whole(part_at(i), part_size(i)));
        CHECK(one.free_blocks == 1u && one.used_blocks == 0u);
        CHECK(one.free_bytes == one.size - (i ? KW_HEAP_REGION_OVERHEAD : KW_HEAP_OVERHEAD));
        CHECK(one.largest == one.free_bytes - HEADER);
        sum += one.size;
        free_sum += one.free_bytes;
    }
    CHECK(kw_heap_info(&heap, i, &one) == KW_EINVAL);
    CHECK(all.size == sum);
    CHECK(all.free_bytes == free_sum && all.free_bytes == total);
    CHECK(all.free_blocks == ELEMENTS(part));

    /* Refused, and nothing has changed: a second time, an overlap at either end, inside, around, too small.
     * 같은 영역 재등록, 양 끝의 겹침, 내부 포함, 외부에서 감싸는 경우, 너무 작은 영역은 거부하며 아무것도 바뀌지 않는다. */
    CHECK(kw_heap_add(&heap, part_at(2), part_size(2)) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, part_at(2) - 100, 108) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, part_at(4) + part_size(4) - 20, 200) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, part_at(0) + 200, 100) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, ram, sizeof(ram)) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, ram + 10400 + MORE, 63) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, ram + 10401 + MORE, 70) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, NULL, 100) == KW_EINVAL);
    CHECK(kw_heap_add(&heap, (void *)(UINTPTR_MAX - 3u), 200) == KW_EINVAL);    /* past the end of the address space
         * 주소 공간 끝을 넘어간다 */
    CHECK(heap.free_bytes == total);

    /* All of every region is one block, and the regions that touch have not joined.
     * 각 영역 전체가 한 블록이고 맞닿은 영역도 합쳐지지 않았다. */
    for (i = 0; i < ELEMENTS(part); i++) {
        void *held[ELEMENTS(part)];
        uint32_t k, n = 0;

        for (k = 0; k <= i; k++) {              /* the largest i blocks first, then one more
                                                 * 가장 큰 블록 i개부터 할당하고 하나 더 시도한다 */
            CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &all) == KW_OK);
            p = (uint8_t *)kw_heap_alloc(&heap, all.largest, KW_NO_WAIT);
            CHECK(p != NULL && ((uintptr_t)p & 7u) == 0u);
            CHECK(region_of(p, all.largest) >= 0);
            memset(p, 0x5A, all.largest);       /* every byte of it is memory of the heap / 모든 바이트가 힙 메모리다 */
            held[n++] = p;
        }
        while (n)
            kw_heap_free(&heap, held[--n]);
        CHECK(heap.free_bytes == total);
    }
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &all) == KW_OK);
    CHECK(all.free_blocks == ELEMENTS(part) && all.used_blocks == 0u);
}

/* Blocks of 8 bytes until nothing is left: every byte of every region is in use.
 * 남는 공간이 없을 때까지 8바이트 블록을 할당한다. 모든 영역의 모든 바이트가 사용 중이다. */
static void test_all_memory(void)
{
    static void *held[1600];
    struct kw_heap_info info;
    uint32_t n = 0, i, total;

    CHECK(kw_heap_init(&heap, NULL, 0) == KW_OK);
    add_all(0);
    total = heap.free_bytes;
    while (n < ELEMENTS(held) && (held[n] = kw_heap_alloc(&heap, 1 + n % 4u, KW_NO_WAIT)) != NULL)
        n++;
    CHECK(n < ELEMENTS(held));
    CHECK(heap.free_bytes == 0);
    for (i = 0; i < ELEMENTS(part); i++) {
        CHECK(kw_heap_info(&heap, i, &info) == KW_OK);
        CHECK(info.free_blocks == 0u && info.free_bytes == 0u && info.largest == 0u);
        CHECK(info.used_blocks == (info.size - (i ? KW_HEAP_REGION_OVERHEAD : KW_HEAP_OVERHEAD)) / SMALLEST);
    }
    for (i = 0; i < n; i += 2u)
        kw_heap_free(&heap, held[i]);
    for (i = 1; i < n; i += 2u)
        kw_heap_free(&heap, held[i]);
    CHECK(heap.free_bytes == total);
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(info.free_blocks == ELEMENTS(part));
#if KW_CFG_MEM_STATS
    CHECK(info.least_free == 0u);
#else
    CHECK(info.least_free == info.free_bytes);
#endif
}

/* ---- sizes, alignment, realloc
 * 크기, 정렬, realloc */
static void test_sizes(void)
{
    struct kw_heap_info info;
    uint32_t n, total;
    uint8_t *p, *q;

    CHECK(kw_heap_init(&heap, ram + 1, 4000 + KW_HEAP_OVERHEAD) == KW_OK);
    total = heap.free_bytes;
    CHECK(kw_heap_alloc(&heap, 0, KW_NO_WAIT) == NULL);
    CHECK(kw_heap_alloc(&heap, 0, KW_FOREVER) == NULL);
    CHECK(kw_heap_alloc(&heap, 0xFFFFFFFFu, KW_NO_WAIT) == NULL);
    CHECK(kw_heap_alloc(&heap, 0xFFFFFFF8u, KW_FOREVER) == NULL);
    CHECK(kw_heap_alloc(&heap, 0x7FFFFFF0u, KW_NO_WAIT) == NULL);
    p = (uint8_t *)kw_heap_alloc(&heap, 40, KW_NO_WAIT);
    for (n = (1u << KW_CFG_HEAP_TLSF_MAX_LOG2) - 40u; n < (1u << KW_CFG_HEAP_TLSF_MAX_LOG2) + 20u; n++) {
        CHECK(kw_heap_alloc(&heap, n, KW_NO_WAIT) == NULL);     /* around the largest block that TLSF has a list for
                                                                 * TLSF가 목록을 제공하는 최대 블록 크기 부근 */
        CHECK(kw_heap_alloc_aligned(&heap, 16, n) == NULL);
        CHECK(kw_heap_realloc(&heap, p, n) == NULL);
    }
    kw_heap_free(&heap, p);
    for (n = 1; n <= 300; n++) {
        p = (uint8_t *)kw_heap_alloc(&heap, n, KW_NO_WAIT);
        q = (uint8_t *)kw_heap_alloc(&heap, n, KW_NO_WAIT);
        CHECK(p && q && (((uintptr_t)p | (uintptr_t)q) & 7u) == 0u);
        CHECK(q >= p + n || p >= q + n);
        memset(p, 1, n);
        memset(q, 2, n);
        CHECK(p[n - 1] == 1 && q[0] == 2);
        kw_heap_free(&heap, p);
        kw_heap_free(&heap, q);
    }
    CHECK(heap.free_bytes == total);
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(kw_heap_alloc(&heap, info.largest + 1u, KW_NO_WAIT) == NULL);
    p = (uint8_t *)kw_heap_alloc(&heap, info.largest, KW_NO_WAIT);
    CHECK(p != NULL && heap.free_bytes == 0u);
    CHECK(kw_heap_alloc(&heap, 1, KW_NO_WAIT) == NULL);
    kw_heap_free(&heap, p);
    kw_heap_free(&heap, NULL);
    CHECK(heap.free_bytes == total);
}

static void test_aligned(void)
{
    static const uint32_t bad[] = { 0, 3, 12, 48, 0xFFFFFFFFu };
    uint32_t align, n, i, total;
    uint8_t *p, *q;

    CHECK(kw_heap_init(&heap, ram + 5, 9000 + KW_HEAP_OVERHEAD) == KW_OK);
    total = heap.free_bytes;
    for (i = 0; i < ELEMENTS(bad); i++)
        CHECK(kw_heap_alloc_aligned(&heap, bad[i], 8) == NULL);
    CHECK(kw_heap_alloc_aligned(&heap, 32, 0) == NULL);
    CHECK(kw_heap_alloc_aligned(&heap, 0x80000000u, 8) == NULL);
    CHECK(kw_heap_alloc_aligned(&heap, 32, 0xFFFFFFF0u) == NULL);
    for (align = 1; align <= 2048u; align *= 2u)
        for (n = 1; n < 200u; n += 13u) {
            q = (uint8_t *)kw_heap_alloc(&heap, n, KW_NO_WAIT);         /* so that the free memory starts elsewhere
                 * 빈 메모리의 시작 위치를 바꾸기 위해서다 */
            p = (uint8_t *)kw_heap_alloc_aligned(&heap, align, n);
            CHECK(p != NULL && ((uintptr_t)p & (align - 1u)) == 0u && ((uintptr_t)p & 7u) == 0u);
            memset(p, 3, n);
            kw_heap_free(&heap, q);
            kw_heap_free(&heap, p);
            CHECK(heap.free_bytes == total);
        }
}

static void test_realloc(void)
{
    uint32_t n, i, total;
    uint8_t *p, *q, *wall;

    CHECK(kw_heap_init(&heap, ram, 5000 + KW_HEAP_OVERHEAD) == KW_OK);
    total = heap.free_bytes;
    CHECK(kw_heap_realloc(&heap, NULL, 0) == NULL);
    p = (uint8_t *)kw_heap_realloc(&heap, NULL, 1);
    p[0] = 7;
    for (n = 2; n <= 400u; n += 3u) {                   /* grows where it is: nothing lies behind it
                                                         * 뒤에 아무것도 없어 제자리에서 커진다 */
        q = (uint8_t *)kw_heap_realloc(&heap, p, n);
        CHECK(q == p);
        for (i = n > 4u ? n - 3u : 1u; i < n; i++)
            p[i] = (uint8_t)(7u + i);
    }
    n -= 3u;
    wall = (uint8_t *)kw_heap_alloc(&heap, 8, KW_NO_WAIT);
    q = (uint8_t *)kw_heap_realloc(&heap, p, 1000);     /* must move / 이동해야 한다 */
    CHECK(q != NULL && q != p);
    for (i = 0; i < n && q[i] == (uint8_t)(7u + i); i++) { }
    CHECK(i == n);
    CHECK(kw_heap_realloc(&heap, q, 6000) == NULL);     /* too large: the block stays / 너무 커서 기존 블록이 남는다 */
    CHECK(kw_heap_realloc(&heap, q, 0xFFFFFFFFu) == NULL);
    for (i = 0; i < n && q[i] == (uint8_t)(7u + i); i++) { }
    CHECK(i == n);
    p = (uint8_t *)kw_heap_realloc(&heap, q, 20);       /* shrinks where it is, and the rest is free again
                                                         * 제자리에서 줄어들고 나머지는 다시 비게 된다 */
    CHECK(p == q && p[19] == 26);
    q = (uint8_t *)kw_heap_alloc(&heap, 900, KW_NO_WAIT);
    CHECK(q != NULL);
    kw_heap_free(&heap, q);
    kw_heap_free(&heap, wall);
    CHECK(kw_heap_realloc(&heap, p, 0) == NULL);
    CHECK(heap.free_bytes == total);
}

/* ---- pointers that are no block
 * 블록을 가리키지 않는 포인터 */
static void test_bad_free(void)
{
    static kw_heap_t other;
    static uint8_t other_ram[600 + KW_HEAP_OVERHEAD] __attribute__((aligned(8)));
    uint32_t total, bad = (uint32_t)fatal_codes[3];
    uint8_t *p, *q, *r;

    CHECK(kw_heap_init(&heap, NULL, 0) == KW_OK);
    add_all(0);
    total = heap.free_bytes;
    p = (uint8_t *)kw_heap_alloc(&heap, 40, KW_NO_WAIT);
    q = (uint8_t *)kw_heap_alloc(&heap, 40, KW_NO_WAIT);
    r = (uint8_t *)kw_heap_alloc(&heap, 40, KW_NO_WAIT);
    CHECK(p && q && r);
    memset(q, 0, 40);
    kw_heap_free(&heap, q);
    kw_heap_free(&heap, q);                             /* twice, between blocks in use / 사용 중인 블록 사이에서 두 번 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, p);
    kw_heap_free(&heap, p);                             /* twice, at the start of a free block / 빈 블록 시작점에서 두 번 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, q);                             /* twice, in the middle of a free block / 빈 블록 중간에서 두 번 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    CHECK(kw_heap_realloc(&heap, q, 100) == NULL);
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, r);
    kw_heap_free(&heap, r);                             /* twice, joined on both sides / 양쪽과 합쳐진 상태에서 두 번 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    CHECK(heap.free_bytes == total);
    p = (uint8_t *)kw_heap_alloc(&heap, 40, KW_NO_WAIT);
    memset(p, 0, 40);
    CHECK(kw_heap_init(&other, other_ram, sizeof(other_ram)) == KW_OK);
    q = (uint8_t *)kw_heap_alloc(&other, 40, KW_NO_WAIT);
    CHECK(kw_heap_realloc(&other, q, 80) == q);
    kw_heap_free(&other, q + 48);                       /* where the block behind it was, before q grew over its header
                                                         * q가 뒤 블록의 헤더를 덮으며 커지기 전 그 블록이 있던 위치 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    memset(q, 0, 80);
    kw_heap_free(&other, q + 16);                       /* into the block / 블록 내부를 가리킨다 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&other, q);
#if KW_CFG_HEAP_TLSF
    q = (uint8_t *)kw_heap_alloc(&other, 40, KW_NO_WAIT);
    kw_heap_free(&heap, q);                             /* a block of another heap / 다른 힙의 블록 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&other, q);
    kw_heap_free(&heap, p + 4);                         /* no multiple of 8 / 8의 배수가 아니다 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, &total);                        /* outside of every region / 모든 영역 밖 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, part_at(1) + 5);                /* the descriptor of a region / 영역의 기술자 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&heap, ram + 64);                      /* the table of the engine / 힙 구현의 표 */
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    /* Data that looks like a header, of a block that would end 8 bytes behind the memory of the heap.
     * 헤더처럼 보이는 데이터다. 이대로라면 블록이 힙 메모리 끝에서 8바이트 뒤에 끝난다. */
    memset(other_ram, 0, sizeof(other_ram));
    CHECK(kw_heap_init(&other, other_ram, sizeof(other_ram) - 64u) == KW_OK);
    q = (uint8_t *)kw_heap_alloc(&other, 400, KW_NO_WAIT);
    CHECK(q != NULL);
    memset(q, 0, 400);
    ((size_t *)(void *)(q + 64))[-1] = (size_t)(other_ram + sizeof(other_ram) - 64u - (q + 64)) - sizeof(size_t) + 8u;
    kw_heap_free(&other, q + 64);
    CHECK((uint32_t)fatal_codes[3] == ++bad);
    kw_heap_free(&other, q);
    CHECK((uint32_t)fatal_codes[3] == bad);
#endif
    kw_heap_free(&heap, p);
    CHECK((uint32_t)fatal_codes[3] == bad);
    CHECK(heap.free_bytes == total);
}

/* ---- a waiting thread gets the memory of a new region
 * 대기 중인 스레드가 새 영역의 메모리를 얻는다 */
static void *volatile late;

static void waiter(void *arg)
{
    late = kw_heap_alloc(&heap, (uint32_t)(uintptr_t)arg, KW_FOREVER);
    kw_sem_give(&done);
}

static void test_add_wakes(void)
{
    CHECK(kw_heap_init(&heap, NULL, 0) == KW_OK);
    late = NULL;
    spawn("heap-w", waiter, (void *)(uintptr_t)1500, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(late == NULL && heap.nwait == 1u);
    CHECK(kw_heap_add(&heap, part_at(0), 1000u + MORE) == KW_OK);       /* too small / 너무 작다 */
    kw_thread_sleep(3);
    CHECK(late == NULL && heap.nwait == 1u);
    CHECK(kw_heap_add(&heap, part_at(4), part_size(4)) == KW_OK);
    wait_done(1);
    CHECK(late != NULL && region_of(late, 1500) == 1);
    kw_heap_free(&heap, late);
    /* One free with room for three requests ends three waits: nobody of the three frees anything.
     * 요청 세 개를 수용할 공간을 한 번 해제하면 세 대기가 끝난다. 세 스레드 모두 아무것도 해제하지 않는다. */
    {
        void *big;
        int i;

        CHECK(kw_heap_init(&heap, ram, 1000 + KW_HEAP_OVERHEAD) == KW_OK);
        big = kw_heap_alloc(&heap, 900, KW_NO_WAIT);
        for (i = 0; i < 3; i++)
            spawn("heap-w", waiter, (void *)(uintptr_t)200, 9, KW_AFFINITY_ANY);
        kw_thread_sleep(3);
        CHECK(big != NULL && heap.nwait == 3u);
        kw_heap_free(&heap, big);
        wait_done(3);
        CHECK(heap.nwait == 0u && heap.free_bytes < 400u);
    }
    /* A block that becomes smaller wakes, too.
     * 블록이 작아질 때도 대기자를 깨운다. */
    CHECK(kw_heap_init(&heap, ram, 2000 + KW_HEAP_OVERHEAD) == KW_OK);
    late = NULL;
    {
        void *big = kw_heap_alloc(&heap, 1900, KW_NO_WAIT);

        spawn("heap-w", waiter, (void *)(uintptr_t)1000, 9, KW_AFFINITY_ANY);
        kw_thread_sleep(3);
        CHECK(big != NULL && late == NULL);
        CHECK(kw_heap_realloc(&heap, big, 100) == big);
        wait_done(1);
        CHECK(late != NULL);
        kw_heap_free(&heap, late);
        kw_heap_free(&heap, big);
    }
}

/* ---- threads on every core, and regions that come while they work
 * 모든 코어의 스레드와 작업 중 추가되는 영역 */
#define USERS 4
#define HELD  12
static volatile int user_bad, users_stop;
static volatile uint32_t user_rounds;

static void isr_user(void *arg)
{
    void **p = (void **)arg;

    kw_heap_free(&heap, *p);
    *p = kw_heap_alloc(&heap, 24, KW_NO_WAIT);
}

static void user(void *arg)
{
    uint32_t seed = 77u + (uint32_t)(uintptr_t)arg, k, s, n, i, size[HELD] = { 0 };
    uint8_t *held[HELD] = { NULL }, *p;

    while (!users_stop) {
        k = (seed = seed * 1103515245u + 12345u) >> 12;
        s = k % HELD;
        n = 1u + (k >> 5) % ((k & 0x400u) ? 60u : 500u);
        p = held[s];
        for (i = 0; p && i < size[s]; i += 1u + i / 8u)
            if (p[i] != (uint8_t)(s + 16u * (uintptr_t)arg))
                user_bad = 1;
        if (!p) {
            p = (uint8_t *)((k & 0x800u) ? kw_heap_alloc_aligned(&heap, 32, n) : kw_heap_alloc(&heap, n, k & 0x1000u ? 2u : KW_NO_WAIT));
            if (p && ((uintptr_t)p & ((k & 0x800u) ? 31u : 7u)))
                user_bad = 2;
        } else if (k & 0x2000u) {
            uint8_t *q = (uint8_t *)kw_heap_realloc(&heap, p, n);

            if (!q)
                continue;
            for (i = 0; i < n && i < size[s]; i += 1u + i / 8u)
                if (q[i] != (uint8_t)(s + 16u * (uintptr_t)arg))
                    user_bad = 3;
            p = q;
        } else {
            kw_heap_free(&heap, p);
            p = NULL;
        }
        held[s] = p;
        size[s] = n;
        if (p)
            memset(p, (int)(uint8_t)(s + 16u * (uintptr_t)arg), n);
        (void)__atomic_add_fetch(&user_rounds, 1, __ATOMIC_RELAXED);
    }
    for (s = 0; s < HELD; s++)
        kw_heap_free(&heap, held[s]);
    kw_sem_give(&done);
}

static void test_add_in_use(void)
{
    struct kw_heap_info info;
    uint32_t i, total = 0, before;
    void *isr_block = NULL;

    CHECK(kw_heap_init(&heap, part_at(0), part_size(0)) == KW_OK);
    user_bad = users_stop = 0;
    user_rounds = 0;
    for (i = 0; i < USERS; i++)
        spawn("heap-u", user, (void *)(uintptr_t)i, 12, KW_AFFINITY_ANY);
    for (i = 1; i < ELEMENTS(part); i++) {
        before = user_rounds;
        while (user_rounds - before < 300u)
            kw_thread_sleep(1);
        CHECK(kw_heap_add(&heap, part_at(i), part_size(i)) == KW_OK);
        kw_sim_isr(i % NCORES, isr_user, &isr_block);
    }
    before = user_rounds;
    while (user_rounds - before < 2000u)
        kw_thread_sleep(1);
    users_stop = 1;
    wait_done(USERS);
    kw_heap_free(&heap, isr_block);
    CHECK(user_bad == 0);
    for (i = 0; kw_heap_info(&heap, i, &info) == KW_OK; i++) {
        CHECK(info.used_blocks == 0u && info.free_blocks == 1u);
        total += info.free_bytes;
    }
    CHECK(i == ELEMENTS(part));
    CHECK(total == heap.free_bytes);
}

/* ---- no wake-up is lost: more threads than blocks, and the only event that can end a wait is one free on some core
 * 블록보다 스레드가 많고 어느 코어에서든 해제 하나만 대기를 끝낼 수 있을 때 깨우기 누락이 없어야 한다 */
#define TAKERS 4
#define ROUNDS 500u
static volatile uint32_t taken, taken_most, timed_out;

static void isr_give(void *arg)
{
    void *own = kw_heap_alloc(&heap, 8, 5);             /* an interrupt never waits, and the two blocks leave room for this
                                                         * 인터럽트에서는 절대 기다리지 않으며 두 블록을 빼고도 이만큼 공간이
                                                         * 남는다 */

    (void)__atomic_sub_fetch(&taken, 1, __ATOMIC_SEQ_CST);
    kw_heap_free(&heap, arg);
    kw_heap_free(&heap, own);
}

static void taker(void *arg)
{
    uint32_t i, now, who = (uint32_t)(uintptr_t)arg;
    void *p;

    for (i = 0; i < ROUNDS; i++) {
        /* Every fourth wait has a short time-out: the thread leaves the queue while others free.
         * 네 번째 대기마다 짧은 제한 시간을 둔다. 다른 스레드가 해제하는 동안 대기 스레드가 큐에서 빠진다. */
        while ((p = kw_heap_alloc(&heap, 700, (i + who) % 4u ? KW_FOREVER : 1u)) == NULL)
            (void)__atomic_add_fetch(&timed_out, 1, __ATOMIC_RELAXED);
        now = __atomic_add_fetch(&taken, 1, __ATOMIC_SEQ_CST);
        if (now > taken_most)
            taken_most = now;
        memset(p, (int)who, 700);
        if (i % 3u == 0u)
            kw_thread_yield();
        if (i % 2u) {
            kw_sim_isr((i / 2u + who) % NCORES, isr_give, p);
        } else {
            (void)__atomic_sub_fetch(&taken, 1, __ATOMIC_SEQ_CST);
            kw_heap_free(&heap, p);
        }
    }
    kw_sem_give(&done);
}

static void test_every_wake(void)
{
    uint32_t i, total;

    CHECK(kw_heap_init(&heap, ram + 3, 1500 + KW_HEAP_OVERHEAD) == KW_OK);
    total = heap.free_bytes;
    taken = taken_most = timed_out = 0;
    for (i = 0; i < TAKERS; i++)
        spawn("heap-t", taker, (void *)(uintptr_t)i, 12, KW_AFFINITY_ANY);
    wait_done(TAKERS);
    CHECK(taken == 0u && taken_most <= 2u);
    CHECK(heap.nwait == 0u && heap.free_bytes == total);
}

#if KW_CFG_MEM_STATS
static void test_least_free(void)
{
    struct kw_heap_info info;
    uint32_t total, after;
    void *p;

    CHECK(kw_heap_init(&heap, part_at(0), part_size(0)) == KW_OK);
    total = heap.free_bytes;
    p = kw_heap_alloc(&heap, 3000, KW_NO_WAIT);
    after = heap.free_bytes;
    kw_heap_free(&heap, p);
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(p != NULL && info.free_bytes == total && info.least_free == after);
    CHECK(kw_heap_add(&heap, part_at(2), part_size(2)) == KW_OK);       /* counts as if it had been there before
         * 처음부터 있었던 것처럼 센다 */
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(info.least_free == after + heap.free_bytes - total);
    after = info.least_free;
    p = kw_heap_realloc(&heap, kw_heap_alloc(&heap, 100, KW_NO_WAIT), 5000);
    CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
    CHECK(p != NULL && info.least_free < after && info.least_free <= info.free_bytes);
    CHECK(kw_heap_info(&heap, 1, &info) == KW_OK && info.least_free == info.free_bytes);
}
#endif

#if KW_CFG_SYS_HEAP && KW_CFG_SIM_BUS           /* in firmware the build has the table: tests/target/heap
                                                 * 펌웨어에서는 빌드가 표를 제공한다(tests/target/heap) */
/* ---- the system heap over the pieces of a made-up chip: kw_kernel_init() has registered them
 * 가상 칩의 여러 영역에 걸친 시스템 힙이다. kw_kernel_init()이 영역을 등록했다 */
static uint8_t sys_ram[9000] __attribute__((aligned(8)));
const struct kw_heap_piece kw_heap_pieces[] = {
    { sys_ram + 1, sys_ram + 258, 0, 0, 0 },
    { sys_ram + 300, sys_ram + 300, 0, 0, 1 },                          /* the link has left nothing / 링크 후 남은 것이 없다 */
    { sys_ram + 304, sys_ram + 1300, KW_HEAP_PIECE_NO_DMA, 0, 2 },
    { sys_ram + 1300, sys_ram + 1350, 0, 0, 3 },                        /* too small / 너무 작다 */
    { sys_ram + 1360, sys_ram + 7000, 0, 0, 4 },                        /* the largest: the first region / 첫 영역이 가장 크다 */
    { sys_ram + 7000, sys_ram + 8111, 0, 0, 4 }
};
const uint32_t kw_heap_npieces = ELEMENTS(kw_heap_pieces);

static void test_sys_heap(void)
{
    static const uint8_t order[] = { 4, 0, 5 };
    struct kw_heap_info info;
    uint32_t i, total = kw_sys_heap.free_bytes;
    uint8_t *p, *q;

    for (i = 0; i < ELEMENTS(order); i++) {
        const struct kw_heap_piece *piece = &kw_heap_pieces[order[i]];

        CHECK(kw_heap_info(&kw_sys_heap, i, &info) == KW_OK);
        CHECK(info.base == (((uintptr_t)piece->start + 7u) & ~(uintptr_t)7));
        CHECK(info.size == whole(piece->start, (uint32_t)(piece->end - piece->start)));
    }
    CHECK(kw_heap_info(&kw_sys_heap, i, &info) == KW_EINVAL);

    CHECK(kw_malloc(0) == NULL && kw_calloc(0, 5) == NULL && kw_calloc(5, 0) == NULL);
    CHECK(kw_malloc(6000) == NULL);
    CHECK(kw_calloc(0x10000u, 0x10001u) == NULL);
    kw_free(NULL);
    p = (uint8_t *)kw_malloc(100);
    CHECK(p != NULL && ((uintptr_t)p & 7u) == 0u);
    memset(p, 0xEE, 100);
    kw_free(p);
    p = (uint8_t *)kw_calloc(25, 4);
    for (i = 0; p && i < 100u && !p[i]; i++) { }
    CHECK(i == 100u);
    p[99] = 42;
    q = (uint8_t *)kw_realloc(p, 3000);
    CHECK(q != NULL && q[99] == 42 && q[98] == 0);
    p = (uint8_t *)kw_malloc_aligned(256, 300);
    CHECK(p != NULL && ((uintptr_t)p & 255u) == 0u);
    kw_free(p);
    CHECK(kw_realloc(q, 0) == NULL);
    CHECK(kw_sys_heap.free_bytes == total);
}
#endif

KW_TESTS_BEGIN
    KW_TEST(test_regions)
    KW_TEST(test_all_memory)
    KW_TEST(test_sizes)
    KW_TEST(test_aligned)
    KW_TEST(test_realloc)
    KW_TEST(test_bad_free)
    KW_TEST(test_add_wakes)
    KW_TEST(test_add_in_use)
    KW_TEST(test_every_wake)
#if KW_CFG_MEM_STATS
    KW_TEST(test_least_free)
#endif
#if KW_CFG_SYS_HEAP && KW_CFG_SIM_BUS           /* in firmware the build has the table: tests/target/heap
                                                 * 펌웨어에서는 빌드가 표를 제공한다(tests/target/heap) */
    KW_TEST(test_sys_heap)
#endif
KW_TESTS_END
