/* kw-rtos, Cortex-M: stack guard. 32 read-only bytes near the bottom of the running thread's stack:
 * a push that reaches them faults at once. MPU region 0.
 *
 * With an FPU 128 bytes: the CPU stacks 104 bytes for a thread with an FP context, but writes only the lowest 32 of them
 * and leaves the rest open (lazy stacking), so it would step over a guard of 32 bytes and write below the stack. A region
 * is aligned to its size: a stack that is aligned to 128 bytes loses no more than these. The idle thread has no FP
 * context.
 * kw-rtos Cortex-M 스택 가드다. 실행 중인 스레드의 스택 하단 근처 32바이트를 읽기 전용으로 둬 push가 닿는 즉시 폴트가 나게
 * 한다. MPU 영역 0을 쓴다. FPU가 있으면 128바이트다. FP 문맥이 있는 스레드에서는 CPU가 스택에 104바이트를 확보하되 맨 아래
 * 32바이트만 쓰고 나머지는 지연 스태킹용으로 비워 두므로 32바이트 가드를 건너뛰고 스택 아래에 쓸 수 있다. 영역은 자체 크기에
 * 맞춰 정렬되므로 128바이트로 정렬한 스택은 그 이상 공간을 잃지 않는다. 유휴 스레드에는 FP 문맥이 없다. */
#include "kw_internal.h"
#include "kw_arm_scs.h"

#if KW_CFG_MPU_STACK_GUARD
/* RASR: XN, AP = read-only, and the memory type that the default map gives the RAM below the region: Normal, write-back,
 * not shareable. With the type bits left 0 it would be Strongly-ordered, and a Cortex-M7 would read the RAM past the data
 * cache: the magic word and the fill pattern that kw_thread_create() wrote can still be in the cache only.
 * RASR은 XN과 읽기 전용 AP를 설정한다. 메모리 타입은 기본 맵에서 해당 영역 아래의 RAM과 같은 Normal, write-back, 비공유로
 * 설정한다. 타입 비트를 0으로 두면 Strongly-ordered가 돼 Cortex-M7이 데이터 캐시를 거치지 않고 RAM을 읽는다.
 * kw_thread_create()가 쓴 매직 워드와 채움 패턴은 아직 캐시에만 있을 수 있다. */
#if KW_ARM_V6M
#define READ_ONLY ((1u << 28) | (6u << 24) | (3u << 16))                /* C, B; TEX does not exist / C와 B를 쓴다. TEX는 없다. */
#else
#define READ_ONLY ((1u << 28) | (6u << 24) | (1u << 19) | (3u << 16))   /* TEX = 1, C, B: write-allocate
     * TEX = 1, C, B는 write-allocate다. */
#endif

void kw_arm_mpu_guard(kw_thread_t *t)           /* from kw_sched_swap(): the exception return replaces ISB
                                                 * kw_sched_swap()에서 호출한다. 예외 복귀가 ISB를 대신한다. */
{
    uint32_t base = (uint32_t)(uintptr_t)(t->stack_base ? t->stack_base : kw_arm_istack[t->last_cpu]);
    uint32_t g = (base + 4u + 31u) & ~31u;      /* first 32-byte block above the magic word / 매직 워드 위의 첫 32바이트 블록 */
#if KW_ARM_V6M                                  /* smallest region 256 bytes: enable 1 of its 8 sub-regions
                                                 * 최소 영역이 256바이트이므로 하위 영역 8개 중 1개를 켠다. */
    uint32_t size = 7u << 1 | (0xFFu & ~(1u << ((g >> 5) & 7u))) << 8;

    g &= ~255u;
#else
    uint32_t size = 4u << 1;                    /* 2^(4 + 1) bytes / 크기는 2^(4 + 1)바이트다. */

#if KW_CFG_FPU
    if (t->stack_base) {
        g = (base + 127u) & ~127u;              /* the magic word may lie in it: it is only read
                                                 * 매직 워드는 읽기만 하므로 이 안에 있어도 된다. */
        size = 6u << 1;
    }
#endif
#endif
    MPU_RNR = 0;
    MPU_RASR = 0;                               /* off while base and size do not belong together
                                                 * 기준 주소와 크기가 서로 맞지 않는 동안에는 끈다. */
    MPU_RBAR = g;
    MPU_RASR = READ_ONLY | size | 1u;           /* enable / 활성화한다. */
#if KW_ARM_M7                                   /* M0+, M3 and M4 do without (Arm DAI 0321A, 4.17)
                                                 * M0+, M3, M4에서는 생략한다(Arm DAI 0321A, 4.17). */
    kw_arm_dsb();
#endif
}

void kw_arm_mpu_init(uint32_t core)
{
    uint32_t i, n = (MPU_TYPE >> 8) & 0xFFu;

    if (!n)
        kw_fatal_hook(5, NULL);                 /* KW_SOC_HAS_MPU is wrong / KW_SOC_HAS_MPU 설정이 잘못됐다. */
    for (i = 0; i < n; i++) {
        MPU_RNR = i;
        MPU_RASR = 0;
    }
    kw_arm_mpu_guard(&kw_cpu_ptr(core)->idle);
    MPU_CTRL = 5u;                              /* ENABLE, PRIVDEFENA: default map for the rest
                                                 * ENABLE, PRIVDEFENA로 나머지 영역에는 기본 맵을 적용한다. */
    kw_arm_dsb();
    kw_arm_isb();
}
#endif
