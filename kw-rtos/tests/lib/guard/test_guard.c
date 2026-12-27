/* The record of a storage guard (kw/guard.h): what a trip leaves behind, the hook, the latch, trips on several cores.
 * 저장장치 보호 기록(kw/guard.h)에서 작동 후 남는 내용, 훅, 래치, 여러 코어의 동시 작동을 확인한다. */
#include <kw/guard.h>
#include "kw_test.h"
#include <kw/kw_atomic.h>

static kw_atomic_t hooks;
static struct kw_guard_trip told;
void kw_guard_hook(const struct kw_guard_trip *t)
{
    told = *t;
    (void)kw_atomic_inc(&hooks);
}

static void test_before(void)
{
    struct kw_guard_trip t = { 1, 2, 3, 4, 5, 6 };

    kw_guard_get(&t);
    CHECK(sizeof t == 16 && t.trips == 0 && t.start == 0 && t.count == 0 && t.site == KW_GUARD_SITE_NONE && t.latched == 0);
    CHECK(!kw_guard_latched() && kw_atomic_get(&hooks) == 0);
}

static void test_trip(void)
{
    struct kw_guard_trip t;

    CHECK(kw_guard_trip(KW_GUARD_SITE_SPINOR, 0x00FFF000u, 4096) == KW_EGUARD);
    kw_guard_get(&t);
#if KW_CFG_STORAGE_GUARD > 1
    CHECK(t.trips == 1 && t.site == KW_GUARD_SITE_SPINOR && t.start == 0x00FFF000u && t.count == 4096);
    CHECK(t.latched == KW_CFG_STORAGE_GUARD_LATCH && kw_guard_latched() == KW_CFG_STORAGE_GUARD_LATCH);
    CHECK(kw_atomic_get(&hooks) == 1 && memcmp(&told, &t, sizeof t) == 0);
    CHECK(kw_guard_trip(KW_GUARD_SITE_SEAL, 7, 8) == KW_EGUARD);            /* counted; the first one stays
         * 횟수를 세고 첫 기록은 남긴다. */
    kw_guard_get(&t);
    CHECK(t.trips == 2 && t.site == KW_GUARD_SITE_SPINOR && t.start == 0x00FFF000u && kw_atomic_get(&hooks) == 2);
#else
    CHECK(t.trips == 0 && t.site == KW_GUARD_SITE_NONE && kw_atomic_get(&hooks) == 0 && !kw_guard_latched());
#endif
}

#if KW_CFG_STORAGE_GUARD_LATCH
static void test_saturates(void)
{
    struct kw_guard_trip t;

    kw_guard_record.trips = 0xFFFFFFFEu;
    (void)kw_guard_trip(KW_GUARD_SITE_NOR, 1, 1);
    (void)kw_guard_trip(KW_GUARD_SITE_NOR, 1, 1);
    (void)kw_guard_trip(KW_GUARD_SITE_NOR, 1, 1);
    kw_guard_get(&t);
    CHECK(t.trips == 0xFFFFFFFFu && t.site == KW_GUARD_SITE_SPINOR);
    memset(&kw_guard_record, 0, sizeof kw_guard_record);
    CHECK(!kw_guard_latched());
}

/* Several cores trip at once: one of them is the first, and its three numbers belong together.
 * 여러 코어가 한꺼번에 보호 기능을 작동시킨다. 그중 하나가 최초이며 기록된 세 숫자가 모두 그 코어의 것이어야 한다. */
#define TRIPPERS 4u
#define TIMES    500u
static kw_thread_t threads[TRIPPERS];
static uint32_t stacks[TRIPPERS][1024];

static void tripper(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg, i;

    for (i = 0; i < TIMES; i++)
        (void)kw_guard_trip(id, id * 100u, id * 1000u);
}

static void test_cores(void)
{
    struct kw_guard_trip t;
    uint32_t i;

    kw_atomic_set(&hooks, 0);
    for (i = 0; i < TRIPPERS; i++)
        CHECK(kw_thread_create(&threads[i], "trip", tripper, (void *)(uintptr_t)(i + 1u), stacks[i], sizeof stacks[i], 12,
                               KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < TRIPPERS; i++)
        CHECK(kw_thread_join(&threads[i], 5000) == KW_OK);
    kw_guard_get(&t);
    CHECK(t.trips == TRIPPERS * TIMES && kw_atomic_get(&hooks) == TRIPPERS * TIMES && t.latched == 1);
    CHECK(t.site >= 1u && t.site <= TRIPPERS && t.start == t.site * 100u && t.count == t.site * 1000u);
}
#endif

/* A check with a layer is its condition; the host counts the refusals.
 * 계층이 있는 검사의 결과는 해당 조건의 값이다. 호스트는 거부 횟수를 센다. */
static void test_check(void)
{
    memset(kw_guard_seen, 0, sizeof kw_guard_seen);
    CHECK(KW_GUARD_CHECK(FS_L3, 1 == 1) == 1 && KW_GUARD_CHECK(FS_L3, 1 == 2) == 0 && KW_GUARD_CHECK(FS_L3, 0) == 0);
    CHECK(kw_guard_seen[KW_GUARD_FS_L3] == 2 && kw_guard_seen[KW_GUARD_SEAL] == 0);
}

/* The buffer of a read, against the code and against the end of the address space.
 * 읽기 버퍼를 코드 영역과 주소 공간 끝에 대조한다. */
static void test_dest(void)
{
    uint8_t *const code = (uint8_t *)0x20001000u, *const last = (uint8_t *)UINTPTR_MAX;
    static const struct { int32_t at; uint32_t len; int ok; } t[] = {
        { -4096, 4096, 1 }, { -4096, 4097, 0 }, { -1, 1, 1 }, { -1, 2, 0 }, { 0, 1, 0 }, { 1, 0, 1 }, { 1, 8, 0 }, { 511, 1, 0 }, { 512, 1, 1 },
        { 512, 0x10000, 1 }, { -8, 1024, 0 }, { -0x1000, 0xFFFFFFFFu, 0 }, { 512, 0xFFFFFFFFu, UINTPTR_MAX > 0xFFFFFFFFu },
    };
    uint32_t i;

    CHECK(kw_guard_dest(code, 512) && !kw_guard_dest(NULL, 1) && kw_guard_dest(last - 16, 16) && !kw_guard_dest(last - 16, 17));
    kw_guard_code[0] = (uintptr_t)code;
    kw_guard_code[1] = (uintptr_t)code + 512u;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        CHECK(kw_guard_dest(code + t[i].at, t[i].len) == t[i].ok);
    CHECK(!kw_guard_dest(NULL, 1) && kw_guard_dest(last - 16, 16) && !kw_guard_dest(last - 16, 17));
    kw_guard_code[0] = kw_guard_code[1] = 0u;
}

KW_TESTS_BEGIN
    KW_TEST(test_before)
    KW_TEST(test_trip)
#if KW_CFG_STORAGE_GUARD_LATCH
    KW_TEST(test_saturates)
    KW_TEST(test_cores)
#endif
    KW_TEST(test_check)
    KW_TEST(test_dest)
KW_TESTS_END
