/* kw-rtos, Cortex-M7: caches. Line = 32 bytes.
 * kw-rtos Cortex-M7 캐시다. 라인 크기는 32바이트다. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

#if KW_CFG_ARM_CACHE
static void by_line(volatile uint32_t *reg, uint32_t addr, uint32_t len)
{
    uint32_t a = addr & ~31u, end = addr + len;

    kw_arm_dsb();                               /* earlier stores are seen by the operation / 이 연산에서 앞선 쓰기가 보인다. */
    for (; a < end; a += 32u)
        *reg = a;
    kw_arm_dsb();
    kw_arm_isb();
}

#if KW_CFG_ARM_DCACHE
/* Writes set and way of every line of the level 1 data cache of this core to `reg`. A Cortex-M7 has four ways, whatever the
 * size: the way is in bits 31:30.
 * 이 코어의 레벨 1 데이터 캐시 모든 라인에 대해 세트와 웨이를 `reg`에 쓴다. Cortex-M7은 크기에 관계없이 4웨이이며 웨이는 비트
 * 31:30에 들어간다. */
static void every_line(volatile uint32_t *reg)
{
    uint32_t id, s, w, sets, ways;

    SCB_CSSELR = 0;                             /* level 1, data / 레벨 1 데이터 캐시 */
    kw_arm_dsb();
    id = SCB_CCSIDR;
    sets = ((id >> 13) & 0x7FFFu) + 1u;
    ways = ((id >> 3) & 0x3FFu) + 1u;
    for (s = 0; s < sets; s++)
        for (w = 0; w < ways; w++)
            *reg = (w << 30) | (s << 5);
    kw_arm_dsb();
}

void kw_arm_dcache_clean_all(void) { every_line(&SCB_DCCSW); }
void kw_arch_dcache_clean(const void *addr, uint32_t len) { by_line(&SCB_DCCMVAC, (uint32_t)(uintptr_t)addr, len); }
void kw_arch_dcache_invalidate(void *addr, uint32_t len) { by_line(&SCB_DCIMVAC, (uint32_t)(uintptr_t)addr, len); }
#endif

struct range { uint32_t addr, len; };
static void code_sync_here(void *arg)
{
    const struct range *r = (const struct range *)arg;
#if KW_CFG_ARM_DCACHE
    by_line(&SCB_DCCMVAU, r->addr, r->len);     /* new code out of the data cache / 새 코드를 데이터 캐시에서 내보낸다. */
#endif
    by_line(&SCB_ICIMVAU, r->addr, r->len);     /* stale code out of the instruction cache
                                                 * 오래된 코드를 명령어 캐시에서 제거한다. */
}

void kw_arch_code_sync(const void *addr, uint32_t len)
{
    struct range r;
    r.addr = (uint32_t)(uintptr_t)addr;
    r.len = len;
#if KW_CFG_NUM_CORES > 1
    if (kw_smp_call(0xFFFFFFFFu, code_sync_here, &r) != KW_OK)  /* every core has its own cache / 각 코어에 별도 캐시가 있다. */
        code_sync_here(&r);                     /* before the kernel runs: the others clear theirs when they start
                                                 * 커널 실행 전이다. 다른 코어는 시작할 때 각자 캐시를 지운다. */
#else
    code_sync_here(&r);
#endif
}

void kw_arm_cache_init(void)                    /* every core, from kw_arm_start_prepare()
                                                 * 모든 코어에서 kw_arm_start_prepare()가 호출한다. */
{
#if KW_CFG_ARM_ICACHE
    SCB_ICIALLU = 0;                            /* contents are random after reset / 리셋 뒤에는 내용이 임의의 값이다. */
    kw_arm_dsb();
    kw_arm_isb();
    SCB_CCR |= 1u << 17;
#endif
#if KW_CFG_ARM_DCACHE
    every_line(&SCB_DCISW);                     /* invalidate: contents are random after reset
                                                 * 리셋 뒤에는 내용이 임의의 값이므로 무효화한다. */
    SCB_CCR |= 1u << 16;
#endif
    kw_arm_dsb();
    kw_arm_isb();
}
#endif /* KW_CFG_ARM_CACHE / KW_CFG_ARM_CACHE 조건 끝. */
