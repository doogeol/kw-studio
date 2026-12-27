/* kw-rtos tests: a region above the limit of the TLSF engine is cut into several, and nothing of it is lost. The image is
 * built with a limit of 4096 bytes (KW_CFG_HEAP_TLSF_MAX_LOG2=12).
 * kw-rtos에서 TLSF 한도를 넘는 영역이 손실 없이 여러 영역으로 나뉘는지 시험한다. 한도를
 * 4096바이트(KW_CFG_HEAP_TLSF_MAX_LOG2=12)로 빌드한 이미지다. */
#include "kw_test.h"

#define LIMIT (1u << KW_CFG_HEAP_TLSF_MAX_LOG2)
static uint8_t ram[4u * LIMIT] __attribute__((aligned(8)));
static kw_heap_t heap;

static void test_cut(void)
{
    static const uint32_t extra[] = { 0, 8, 56, 64, 72, 3000 };
    const uint32_t table = KW_HEAP_OVERHEAD - KW_HEAP_REGION_OVERHEAD;
    struct kw_heap_info info;
    uint32_t i, k, sum, size;

    for (i = 0; i < sizeof(extra) / sizeof(extra[0]); i++) {
        size = 2u * LIMIT + table + extra[i];
        CHECK(kw_heap_init(&heap, ram, size) == KW_OK);
        for (k = 0, sum = 0; kw_heap_info(&heap, k, &info) == KW_OK; k++) {
            CHECK(info.size >= KW_HEAP_REGION_MIN && info.size <= LIMIT + (k ? 0u : table));
            CHECK(info.free_blocks == 1u);
            CHECK(info.base == (uintptr_t)ram + sum);
            sum += info.size;
        }
        CHECK(sum == size);
        CHECK(k == (extra[i] ? 3u : 2u));
        CHECK(kw_heap_alloc(&heap, LIMIT, KW_NO_WAIT) == NULL);
        CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK && info.size == size);
        for (k = 0; k < 2u; k++) {                      /* the largest blocks, one of each whole region
                                                         * 온전한 영역마다 가장 큰 블록 하나씩 */
            CHECK(kw_heap_info(&heap, KW_HEAP_ALL, &info) == KW_OK);
            CHECK(info.largest > LIMIT - 200u && kw_heap_alloc(&heap, info.largest, KW_NO_WAIT) != NULL);
        }
    }
}

KW_TESTS_BEGIN
    KW_TEST(test_cut)
KW_TESTS_END
