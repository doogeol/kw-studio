/* Software mutual exclusion on NCORES cores that run the same code (built for Cortex-M0, see test_locks.py).
 *
 * The host starts every core at one of the worker functions with its number in r0 and a stack of its own; there
 * is no start code, so nothing here may need .data.  A worker takes the lock 'rounds' times, increments the shared
 * counter with a plain load / add / store, and then sleeps for good.
 * 같은 코드를 실행하는 NCORES개 코어 사이의 소프트웨어 상호 배제다(Cortex-M0용 빌드, test_locks.py 참조). 호스트가 코어마다
 * r0에 코어 번호를 넣고 전용 스택을 지정해 작업 함수 중 하나에서 시작한다. 시작 코드가 없어 .data에 의존하면 안 된다. 작업자는
 * rounds번 잠금을 잡고 일반 읽기, 덧셈, 저장으로 공유 카운터를 증가시킨 뒤 계속 잠든다. */
#include <stdint.h>

#ifndef NCORES
#define NCORES 3
#endif
#define NOINLINE __attribute__((noinline))

volatile uint32_t flag[NCORES];         /* 1: this core wants, or has, the lock
                                         * 1이면 이 코어가 잠금을 원하거나 이미 갖고 있다. */
volatile uint32_t counter, owner, violations, rounds, finished[NCORES];

static inline void barrier(void)
{
    __asm__ volatile ("dmb" ::: "memory");
}

/* Set my flag, look at all the others, take the flag back if any of them is set, try again.
 * 자기 플래그를 올리고 다른 플래그를 모두 본다. 하나라도 올라가 있으면 자기 플래그를 내리고 다시 시도한다. */
NOINLINE void lock_naive(uint32_t me)
{
    for (;;) {
        uint32_t others = 0;
        flag[me] = 1;
        barrier();
        for (uint32_t i = 0; i < NCORES; i++)
            if (i != me)
                others |= flag[i];
        if (!others)
            return;
        flag[me] = 0;
        barrier();
    }
}

/* The same without a branch that depends on the core number: every core has exactly the same path through it.
 * 같은 동작에서 코어 번호에 따른 분기를 없앴다. 모든 코어가 정확히 같은 경로를 거친다. */
NOINLINE void lock_sum(uint32_t me)
{
    for (;;) {
        uint32_t set = 0;
        flag[me] = 1;
        barrier();
        for (uint32_t i = 0; i < NCORES; i++)
            set += flag[i];
        if (set == 1)                   /* only mine / 내 것만 해당한다. */
            return;
        flag[me] = 0;
        barrier();
    }
}

/* Retreat as soon as one other flag is seen: the path length depends on the core number even more.
 * 다른 플래그가 하나라도 보이면 바로 물러난다. 경로 길이가 코어 번호에 더 크게 좌우된다. */
NOINLINE void lock_early(uint32_t me)
{
    uint32_t i;
    do {
        flag[me] = 0;
        barrier();
        flag[me] = 1;
        barrier();
        for (i = 0; i < NCORES; i++)
            if (i != me && flag[i])
                break;
    } while (i < NCORES);
}

/* Burns and Lynch: retreat only for cores with a lower number, wait for those with a higher one.
 * Burns와 Lynch 방식이다. 번호가 낮은 코어에만 양보하고 높은 코어는 기다린다. */
NOINLINE void lock_burns_lynch(uint32_t me)
{
    uint32_t i;
retry:
    flag[me] = 0;
    barrier();
    for (i = 0; i < me; i++)
        if (flag[i])
            goto retry;
    flag[me] = 1;
    barrier();
    for (i = 0; i < me; i++)
        if (flag[i])
            goto retry;
    for (i = me + 1; i < NCORES; i++)
        while (flag[i])
            ;
}

/* A hardware semaphore: reading 0 takes it, writing 0 gives it back.  The software flag is only decoration here.
 * 하드웨어 세마포어다. 0을 읽으면 얻고 0을 쓰면 반납한다. 여기서 소프트웨어 플래그는 형식상 있을 뿐이다. */
NOINLINE void lock_semaphore(uint32_t me)
{
    while (*(volatile uint32_t *)0x40002000)
        ;
    flag[me] = 1;
}

NOINLINE void lock_none(uint32_t me)
{
    (void)me;
}

NOINLINE void unlock(uint32_t me)
{
    barrier();
    flag[me] = 0;
    *(volatile uint32_t *)0x40002000 = 0;       /* nothing listens there, except in the semaphore test
                                                 * 세마포어 테스트에서만 해당 주소에 응답한다. */
}

NOINLINE void critical_section(uint32_t me)
{
    owner = me;
    counter++;
    if (owner != me)
        violations++;
}

#define WORKER(name)                                                    \
    __attribute__((noreturn)) void worker_##name(uint32_t me)           \
    {                                                                   \
        for (uint32_t n = rounds; n; n--) {                             \
            lock_##name(me);                                            \
            critical_section(me);                                       \
            unlock(me);                                                 \
        }                                                               \
        finished[me] = 1;                                               \
        for (;;)                                                        \
            __asm__ volatile ("wfi");                                   \
    }

WORKER(naive)
WORKER(sum)
WORKER(early)
WORKER(burns_lynch)
WORKER(semaphore)
WORKER(none)
