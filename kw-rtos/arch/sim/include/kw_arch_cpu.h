/**
 * @file
 * \~english @brief kw-rtos: host simulation (POSIX threads) half of kw/kw_arch.h, which includes it.
 *
 *           Every kw thread is a host thread; a "core" is a slot that lets exactly one of them run. The kernel runs unmodified
 *           and truly in parallel, so races between cores are exercised. Differences from hardware: a pended switch or interrupt
 *           is taken where the running thread unmasks (at its next kernel call), not at any instruction; a handler excludes the
 *           MASKED sections of the thread on its core, but not its unmasked code, which goes on in parallel.
 * \~korean  @brief kw-rtos의 kw/kw_arch.h가 포함하는 호스트 시뮬레이션(POSIX 스레드) 부분이다.
 *           각 kw 스레드는 호스트 스레드이며 ‘코어’는 그중 정확히 하나만 실행하게 하는 slot이다. 커널을 수정 없이 실제로 병렬
 *           실행해 코어 간 경쟁 상황을 시험한다. 하드웨어와 다른 점이 있다. 대기 중인 전환이나 인터럽트는 임의의 명령에서
 *           처리하지 않고 실행 중인 스레드가 다음 커널 호출에서 마스크를 풀 때 처리한다. 핸들러는 같은 코어 스레드의 마스크
 *           구간과 동시에 실행될 수 없지만 마스크를 푼 코드는 병렬로 계속 실행된다.
 */
#ifndef KW_ARCH_CPU_H
#define KW_ARCH_CPU_H

#define KW_ARCH_STACK_ALIGN      4
#define KW_ARCH_STACK_MIN_WORDS  32
#define KW_ARCH_CACHE_LINE       0
#define KW_ARCH_BUSY_CYCLES_MIN  1

#ifndef __ASSEMBLER__
#define KW_ARCH_KEY_UNMASKED(key) ((key) == 0u)

kw_key_t kw_arch_irq_save(void);
void     kw_arch_irq_restore(kw_key_t key);
uint32_t kw_sim_core(void);                     /**<
     * \~english @brief the core that the calling host thread acts for
     * \~korean  @brief 호출한 호스트 스레드가 맡은 코어
     */
#if KW_CFG_NUM_CORES == 1
#define kw_arch_core_id() 0u
#else
#define kw_arch_core_id() kw_sim_core()
void     kw_arch_ipi(uint32_t core);
#endif
int      kw_arch_in_isr(void);
void     kw_arch_pend_switch(void);
void     kw_arch_cpu_relax(void);
uint32_t kw_arch_cycles_local(void);            /**<
     * \~english @brief host microseconds
     * \~korean  @brief 호스트 시간(마이크로초)
     */
static inline uint64_t kw_arch_cycles_to_us(uint64_t cycles) { return cycles; }
/**
 * \~english @brief The simulation takes pending interrupts only where a thread unmasks.
 *           Paths that never mask (lock-free ones) call this instead, so that a simulated thread can still be preempted there.
 * \~korean  @brief 시뮬레이션은 스레드가 마스크를 풀 때만 대기 중인 인터럽트를 처리한다.
 *           마스크를 쓰지 않는 경로(lock-free)에서는 이 함수를 대신 호출해 그곳에서도 시뮬레이션 스레드를 선점할 수 있게 한다.
 */
#define KW_ARCH_POLL() kw_arch_irq_restore(kw_arch_irq_save())

/**
 * \~english @brief A plain access of the target is a relaxed one here, so a missing kw_smp_mb() can be seen on a weakly ordered
 *           host.
 *           The barrier is real with one core too: a handler is another host thread.
 * \~korean  @brief 타깃의 일반 접근을 여기서는 relaxed로 처리해 메모리 순서가 약한 호스트에서 kw_smp_mb() 누락을 발견할 수 있게
 *           한다.
 *           핸들러가 별도 호스트 스레드이므로 코어가 하나여도 실제 배리어를 쓴다.
 */
#define kw_arch_load(p)     __atomic_load_n((p), __ATOMIC_RELAXED)
#define kw_arch_store(p, v) __atomic_store_n((p), (v), __ATOMIC_RELAXED)
#ifdef KW_SIM_NO_BARRIER                        /* negative control of the test suite / 테스트 모음의 음성 대조군 */
#define kw_arch_mb()        kw_barrier()
#else
#define kw_arch_mb()        __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
#define KW_ARCH_MB_ALWAYS   1           /**<
     * \~english @brief kw_smp_mb() is kw_arch_mb() with one core, too
     * \~korean  @brief 코어 하나에서도 kw_smp_mb()는 kw_arch_mb()다.
     */

static inline void kw_arch_dcache_clean(const void *addr, uint32_t len) { (void)addr; (void)len; }
static inline void kw_arch_dcache_invalidate(void *addr, uint32_t len) { (void)addr; (void)len; }
/**
 * \~english @brief After code was written: no core executes stale instructions of the range.
 *           Weak and empty here; the test of a loader may replace it to see the calls. Thread context.
 * \~korean  @brief 코드를 쓴 뒤 어느 코어도 해당 범위의 이전 명령을 실행하지 않게 한다.
 *           여기서는 본문이 빈 weak 함수로 두어 로더 테스트가 교체해 호출을 확인할 수 있다. 스레드 문맥에서 쓴다.
 */
void     kw_arch_code_sync(const void *addr, uint32_t len);

/**
 * \~english @brief Weak: no ROM starts the simulated chip again, so the program ends as a failure.
 *           The test of a caller replaces it and leaves with longjmp().
 * \~korean  @brief weak 함수다.
 *           시뮬레이션 칩을 다시 시작할 ROM이 없어 프로그램이 실패로 끝난다. 호출자 테스트에서는 함수를 교체해 longjmp()로
 *           빠져나간다.
 */
void     kw_arch_reset(void) __attribute__((noreturn));

/**
 * \~english @brief Tickless: a virtual clock shared by all simulated cores.
 * \~korean  @brief tickless에서 모든 시뮬레이션 코어가 공유하는 가상 클록
 */
uint64_t kw_arch_clock_ticks(void);
void     kw_arch_alarm_set(uint64_t tick);
void     kw_arch_clock_skip(uint32_t ticks);

#include <kw_soc.h>                     /* the lock cell and the control of the simulation (kw_sim.h)
                                         * 락 셀과 시뮬레이션 제어(kw_sim.h) */
#endif /* !__ASSEMBLER__ / __ASSEMBLER__가 아닌 경우 */
#endif /* KW_ARCH_CPU_H / KW_ARCH_CPU_H 끝 */
