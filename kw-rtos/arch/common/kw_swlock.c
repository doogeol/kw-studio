/* kw-rtos: the guard as a software lock made of plain loads, stores and a barrier.
 *
 * The protocol: (1) set my flag, (2) look whether another core has its flag up, (3) alone: acquired,
 * (4) not alone, two or more cores have taken the lock at the same time: give my flag up, take it
 * again, look again. A core enters only after a look that has shown it alone.
 * KW_SWLOCK_LITERAL is exactly that. Cores that run in step may then give up and try again together
 * for ever, so the other variants change one rule: a core gives up only for a LOWER-numbered core and
 * then waits until that flag is down; the lowest contender keeps its flag and looks again.
 * KW_SWLOCK_TURN adds a turn word around it: every core gets in after a bounded number of others.
 *
 * tests/emu/kwlockmc.py checks every variant as a model: whoever changes an access here changes the
 * model, too. The words are 0 at start and never written again by start code.
 * kw-rtos에서 일반 읽기, 쓰기, 배리어로 소프트웨어 잠금 가드를 구현한다. (1) 내 플래그를 켠다. (2) 다른 코어가 플래그를 켰는지
 * 본다. (3) 나만 켰으면 잠금을 얻는다. (4) 둘 이상이 동시에 잠금을 잡으려 했다면 내 플래그를 내렸다가 다시 켜고 재검사한다.
 * 나만 켰음을 확인한 후에만 진입한다. KW_SWLOCK_LITERAL은 이 절차 그대로다. 박자가 맞는 코어들이 계속 동시에 포기하고 재시도할
 * 수 있어 다른 변형은 규칙 하나를 바꾼다. 자기보다 번호가 낮은 코어에만 양보하고 그 플래그가 내려갈 때까지 기다린다. 경쟁자 중
 * 번호가 가장 낮은 코어는 자기 플래그를 유지하고 다시 확인한다. KW_SWLOCK_TURN은 차례를 나타내는 워드를 추가해 다른 코어의
 * 진입 횟수가 일정 한도에 이르기 전에 각 코어가 진입하도록 보장한다. tests/emu/kwlockmc.py에서 모든 변형을 모델로 검사하므로
 * 여기서 접근 방식을 바꾸면 모델도 바꾼다. 워드의 시작 값은 0이고 시작 코드가 다시 쓰지 않는다. */
#include "kw_guard.h"

#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_SWLOCK
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
#pragma message "KW_SWLOCK_LITERAL livelocks when cores run in step"    /* #warning would stop under -Werror
     * -Werror에서는 #warning도 빌드를 중단시킨다. */
#endif

#if KW_CFG_SWLOCK_WORD_FLAGS
/* One word per core, written only by that core.
 * 코어마다 한 워드씩 두고 해당 코어만 쓴다. */
static KW_ARCH_SHARED_DATA volatile uint32_t swl_flag[KW_CFG_NUM_CORES];
#define SWL_MINE(me) swl_flag[me]

static void flags_lock(uint32_t me)
{
    uint32_t j;
retry:
    swl_flag[me] = 1u;                              /* (1) / (1)단계 */
    kw_smp_mb();                                    /* (a) my flag is visible before I look
                                                     * (a) 확인하기 전에 내 플래그가 보이게 한다. */
    for (j = 0; j < me; j++)                        /* (2) / (2)단계 */
        if (swl_flag[j]) {                          /* a lower-numbered core contends / 더 낮은 번호의 코어가 경쟁 중이다. */
            swl_flag[me] = 0u;                      /* (4) give up myself / (4) 내가 양보한다. */
            while (swl_flag[j])                     /* wait for it: without this wait the lock can livelock
                                                     * 그 코어를 기다린다. 이 대기가 없으면 라이브락이 생길 수 있다. */
                kw_arch_cpu_relax();
            goto retry;                             /* take again, re-check everything / 다시 잡고 모두 재검사한다. */
        }
    for (j = me + 1u; j < KW_CFG_NUM_CORES; j++)
        while (swl_flag[j])                         /* a higher-numbered core gives up / 더 높은 번호의 코어가 양보한다. */
            kw_arch_cpu_relax();
}                                                   /* (3) alone / (3) 나만 남았다. */

#else
/* One byte per core in one word: one load sees every flag. Little endian, at most 4 cores.
 * 한 워드에 코어마다 한 바이트씩 둬 한 번 읽으면 모든 플래그가 보인다. 리틀엔디언이며 최대 4코어다. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "KW_CFG_SWLOCK_WORD_FLAGS=0 is written for a little-endian CPU"
#endif
static KW_ARCH_SHARED_DATA volatile union { uint32_t all; uint8_t of[4]; } swl_flag;
#define SWL_MINE(me) swl_flag.of[me]

static void flags_lock(uint32_t me)
{
    uint32_t others = ~(0xFFu << (8u * me));
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_LITERAL
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        if (!(swl_flag.all & others))
            return;
        swl_flag.of[me] = 0u;                       /* not alone: everyone gives up / 혼자가 아니므로 모두 양보한다. */
    }
#else
    uint32_t lower = (1u << (8u * me)) - 1u, s;
    for (;;) {
        swl_flag.of[me] = 1u;
        kw_smp_mb();
        while (!((s = swl_flag.all) & lower)) {
            if (!(s & others))
                return;
            kw_arch_cpu_relax();
        }
        swl_flag.of[me] = 0u;
        while (swl_flag.all & lower)
            kw_arch_cpu_relax();
    }
#endif
}
#endif

#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
#if KW_CFG_SWLOCK_WORD_FLAGS
static KW_ARCH_SHARED_DATA volatile uint32_t swl_want[KW_CFG_NUM_CORES];
#else
static KW_ARCH_SHARED_DATA volatile uint8_t swl_want[KW_CFG_NUM_CORES];
#endif
static KW_ARCH_SHARED_DATA volatile uint32_t swl_turn;      /* written only inside the lock / 잠금을 잡은 상태에서만 쓴다. */
#endif

void kw_guard_lock(uint32_t me)
{
#if KW_CFG_LOCK_DEBUG
    if (SWL_MINE(me))
        kw_fatal_hook(2, 0);                       /* recursion, or interrupts were not masked
                                                    * 재귀 호출이거나 인터럽트를 마스킹하지 않았다. */
#endif
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    swl_want[me] = 1u;
    kw_smp_mb();
    for (;;) {                                      /* let the core go first whose turn it is / 자기 차례인 코어를 먼저 보낸다. */
        uint32_t t = swl_turn;
        if (t == me || !swl_want[t])
            break;
        kw_arch_cpu_relax();
    }
#endif
    flags_lock(me);
    kw_smp_mb();                                    /* (b) the look before the protected accesses
                                                     * (b) 보호 대상에 접근하기 전에 확인한다. */
}

void kw_guard_unlock(uint32_t me)
{
#if KW_CFG_SWLOCK_VARIANT == KW_SWLOCK_TURN
    uint32_t t;

    kw_smp_mb();
    swl_want[me] = 0u;
    kw_smp_mb();
    t = swl_turn;
    if (!swl_want[t])                               /* that core does not want, or it was me
                                                     * 그 코어가 원하지 않거나 내 차례였다. */
        swl_turn = t + 1u == KW_CFG_NUM_CORES ? 0u : t + 1u;
#endif
    kw_smp_mb();                                    /* (c) the protected store before the release
                                                     * (c) 잠금을 풀기 전에 보호 대상에 쓴다. */
    SWL_MINE(me) = 0u;
}
#endif
