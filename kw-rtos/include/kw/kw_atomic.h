/**
 * @file
 * \~english @brief kw-rtos atomic operations on 32-bit words, between threads, interrupt handlers and cores.
 *
 *           Every public kw_atomic_ function may be called in every context that the kernel mask covers: threads, interrupt
 *           handlers, boot, with or without interrupts masked. Not in an NMI or fault handler, nor in a handler more urgent than
 *           KW_CFG_KERNEL_IRQ_PRIO. None of them blocks; where the hardware has no exclusive accesses between cores, an operation
 *           waits for the operations of the other cores that came first.
 *
 *           Every one is sequentially consistent with every other one and is a compiler barrier, also in one-core builds: what a
 *           core wrote before an operation is seen by a core that has seen the result of the operation. A word must be
 *           initialised before it is shared, and while it is shared only these functions may write it.
 *
 *           KW_CFG_ATOMIC_BACKEND chooses how the operations are made. A module file calls three functions of its firmware and
 *           runs with every backend.
 *
 *           Compiler atomics (__atomic_, __sync_, _Atomic, atomic_flag) are allowed only here and in arch/: on a Cortex-M0 they
 *           are calls of functions that do not exist, or silently not atomic.
 * \~korean  @brief kw-rtos에서 스레드, 인터럽트 핸들러, 코어 사이에 사용하는 32비트 워드 원자 연산이다.
 *           모든 공개 kw_atomic_ 함수는 커널 마스크가 적용되는 환경에서 호출할 수 있다. 스레드, 인터럽트 핸들러, 부팅 중에
 *           인터럽트를 막았는지와 관계없이 쓸 수 있다. NMI나 결함 핸들러, KW_CFG_KERNEL_IRQ_PRIO보다 우선순위가 높은 핸들러에서는
 *           호출할 수 없다. 스레드를 블록하는 함수는 없다. 다만 하드웨어가 코어 간 배타적 접근을 지원하지 않으면 다른 코어에서
 *           먼저 시작한 연산이 끝나기를 기다린다. 단일 코어 빌드에서도 모든 연산은 서로 순차 일관성을 보장하며 컴파일러 장벽
 *           역할을 한다. 한 코어가 연산 전에 기록한 내용은 그 연산의 결과를 본 다른 코어에도 보인다. 워드는 공유 전에 초기화해야
 *           하며 공유 중에는 이 함수들만 쓸 수 있다. KW_CFG_ATOMIC_BACKEND로 구현 방식을 선택한다. 모듈 파일은 펌웨어 함수 세
 *           개를 호출하므로 어떤 백엔드에서도 실행된다. 컴파일러 원자 연산(__atomic_, __sync_, _Atomic, atomic_flag)은 여기와
 *           arch/에서만 허용한다. Cortex-M0에서는 없는 함수를 호출하거나 아무 경고 없이 원자성이 깨지기 때문이다.
 */
#ifndef KW_ATOMIC_H
#define KW_ATOMIC_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/linker.h>                  /* KW_THIN / KW_THIN 매크로 */

/**
 * \~english @brief A word that only the functions below write while it is shared.
 * \~korean  @brief 공유 중에는 아래 함수만 값을 쓸 수 있는 워드다.
 */
typedef uint32_t kw_atomic_t;

#ifndef kw_barrier                      /**
 * \~english @brief also in kw/kw_arch.h, which a module does not include
 * \~korean  @brief 모듈이 포함하지 않는 kw/kw_arch.h에도 정의되어 있다
 */
#define kw_barrier() __asm__ volatile("" : : : "memory")
#endif

/**
 * \~english @brief With one core and no exclusive accesses the interrupt mask is the whole guard: built-in code has the three
 *           functions below in place.
 *           Everywhere else, and for every module, they are ordinary functions.
 * \~korean  @brief 단일 코어에서 배타적 접근을 지원하지 않으면 인터럽트 마스크만으로 보호한다.
 *           이때 내장 코드에서는 아래 함수 세 개를 호출 위치에 삽입한다. 다른 환경과 모든 모듈에서는 일반 함수다.
 */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP
#define KW_ATOMIC_FN KW_THIN
#else
#define KW_ATOMIC_FN
#endif

/* ---- the three functions that a module file calls -----------------------------------------------
 * A firmware with KW_CFG_MODULES has all three, whatever its backend. Code that is not generic uses the named
 * operations further down.
 * 모듈 파일에서 호출하는 세 함수다. KW_CFG_MODULES를 켠 펌웨어는 백엔드와 관계없이 세 함수를 모두 제공한다. 범용 코드가 아니면
 * 아래에 연산별로 이름을 붙인 함수를 쓴다. */
/**
 * \~english @brief Returns the value of the word.
 * \~korean  @brief 워드 값을 반환한다.
 */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a);
/**
 * \~english @brief Every read-modify-write in one: the new value is ((old & and_mask) ^ xor_mask) + add.
 *           Returns the old one.
 * \~korean  @brief 읽기·수정·쓰기를 한 연산으로 처리한다.
 *           새 값은 ((old & and_mask) ^ xor_mask) + add이며 이전 값을 반환한다.
 */
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add);
/**
 * \~english @brief Stores `desired` only if the word equals `expect`.
 *           Returns the value found: it was stored if that is `expect`.
 * \~korean  @brief 워드 값이 `expect`와 같을 때만 `desired`를 저장한다.
 *           읽은 값을 반환하므로 반환값이 `expect`와 같으면 저장에 성공한 것이다.
 */
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired);

#ifndef KW_MODULE_BUILD                 /* a module is built for any number of cores: it uses the functions only
                                         * 모듈은 코어 수와 무관하게 빌드하므로 함수만 사용한다 */
#include <kw/kw_arch.h>
/**
 * \~english @brief Full barrier between cores: every earlier load and store of this core is ordered before every later one, as
 *           the other cores see them.
 *           Any context. With one core, or with KW_CFG_SMP_BARRIER=0, only the compiler is held back (the simulation always makes
 *           a real barrier): towards devices and bus masters use kw_arch_mb().
 * \~korean  @brief 코어 간 전체 메모리 장벽이다.
 *           다른 코어가 볼 때 현재 코어의 장벽 앞 읽기와 쓰기가 모두 장벽 뒤 읽기와 쓰기보다 먼저 일어나게 한다. 모든 환경에서
 *           호출할 수 있다. 단일 코어이거나 KW_CFG_SMP_BARRIER=0이면 컴파일러의 재배치만 막는다. 시뮬레이션에서는 항상 실제
 *           장벽을 사용한다. 장치와 버스 마스터에는 kw_arch_mb()를 쓴다.
 */
#if (KW_CFG_NUM_CORES > 1 && KW_CFG_SMP_BARRIER) || defined(KW_ARCH_MB_ALWAYS)
#define kw_smp_mb() kw_arch_mb()
#else
#define kw_smp_mb() kw_barrier()
#endif
#endif

/* ---- load and store -----------------------------------------------------------------------------
 * 읽기와 쓰기 */
/**
 * \~english @brief Returns the value of the word.
 * \~korean  @brief 워드 값을 반환한다.
 */
#ifdef KW_MODULE_BUILD
static inline uint32_t kw_atomic_get(const kw_atomic_t *a) { return kw_atomic_load(a); }
#else
static inline uint32_t kw_atomic_get(const kw_atomic_t *a)
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
#endif

/**
 * \~english @brief Stores `v`.
 * \~korean  @brief `v`를 저장한다.
 */
#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND <= KW_ATOMIC_UP
/**
 * \~english @brief NATIVE, UP: a plain store cannot fall between the load and the store of another operation.
 * \~korean  @brief NATIVE와 UP에서는 일반 쓰기가 다른 연산의 읽기와 쓰기 사이에 끼어들 수 없다.
 */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v)
{
    kw_smp_mb();
    kw_arch_store(a, v);
    kw_smp_mb();
}
#else
/**
 * \~english @brief SWLOCK, SYNCLOCK, modules: it could, and would be lost.
 *           The store takes the guard as well.
 * \~korean  @brief SWLOCK, SYNCLOCK, 모듈에서는 끼어들어 쓴 값이 사라질 수 있다.
 *           쓰기도 같은 잠금으로 보호한다.
 */
static inline void kw_atomic_set(kw_atomic_t *a, uint32_t v) { (void)kw_atomic_rmw(a, 0u, v, 0u); }
#endif

#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_UP    /* the bodies for built-in code
     * 내장 코드용 함수 본문 */
KW_ATOMIC_FN uint32_t kw_atomic_load(const kw_atomic_t *a)      /* kw_atomic_get() is static and may not be used here
                                                                 * kw_atomic_get()은 static이라 여기서 사용할 수 없다 */
{
    uint32_t v;
    kw_barrier();
    v = kw_arch_load(a);
    kw_smp_mb();
    return v;
}
KW_ATOMIC_FN uint32_t kw_atomic_rmw(kw_atomic_t *a, uint32_t and_mask, uint32_t xor_mask, uint32_t add)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    kw_arch_store(a, ((old & and_mask) ^ xor_mask) + add);
    kw_arch_irq_restore(key);
    return old;
}
KW_ATOMIC_FN uint32_t kw_atomic_cas_val(kw_atomic_t *a, uint32_t expect, uint32_t desired)
{
    kw_key_t key = kw_arch_irq_save();
    uint32_t old = kw_arch_load(a);

    if (old == expect)
        kw_arch_store(a, desired);
    kw_arch_irq_restore(key);
    return old;
}
#endif

/* ---- read-modify-write: each returns the PREVIOUS value ------------------------------------------
 * 읽기·수정·쓰기 연산은 각각 변경 전 값을 반환한다. */
#if !defined(KW_MODULE_BUILD) && KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
/**
 * \~english @brief Stores `v`.
 * \~korean  @brief `v`를 저장한다.
 */
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return __atomic_exchange_n(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Adds `v`, modulo 2^32.
 * \~korean  @brief `v`를 더한 값을 2^32로 나눈 나머지를 저장한다.
 */
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_add(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Subtracts `v`, modulo 2^32.
 * \~korean  @brief `v`를 뺀 값을 2^32로 나눈 나머지를 저장한다.
 */
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_sub(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Sets the bits that are 1 in `v`.
 * \~korean  @brief `v`에서 1인 비트를 설정한다.
 */
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_or(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Clears the bits that are 0 in `v`.
 * \~korean  @brief `v`에서 0인 비트를 지운다.
 */
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_and(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Inverts the bits that are 1 in `v`.
 * \~korean  @brief `v`에서 1인 비트를 반전한다.
 */
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return __atomic_fetch_xor(a, v, __ATOMIC_SEQ_CST); }
/**
 * \~english @brief Stores `new_v` only if the word equals `old_v`.
 *           Returns 1 if it did, else 0; never fails without a reason.
 * \~korean  @brief 워드 값이 `old_v`와 같을 때만 `new_v`를 저장한다.
 *           저장하면 1, 아니면 0을 반환한다. 값이 같은데 실패하는 일은 없다.
 */
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return __atomic_compare_exchange_n(a, &old_v, new_v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}
#else
static inline uint32_t kw_atomic_xchg(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, 0u, v, 0u); }
static inline uint32_t kw_atomic_add(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, v); }
static inline uint32_t kw_atomic_sub(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, 0u, 0u - v); }
static inline uint32_t kw_atomic_or(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~v, v, 0u); }
static inline uint32_t kw_atomic_and(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, v, 0u, 0u); }
static inline uint32_t kw_atomic_xor(kw_atomic_t *a, uint32_t v) { return kw_atomic_rmw(a, ~0u, v, 0u); }
static inline int kw_atomic_cas(kw_atomic_t *a, uint32_t old_v, uint32_t new_v)
{
    return kw_atomic_cas_val(a, old_v, new_v) == old_v;
}
#endif
/**
 * \~english @brief Adds 1.
 * \~korean  @brief 1을 더한다.
 */
static inline uint32_t kw_atomic_inc(kw_atomic_t *a) { return kw_atomic_add(a, 1u); }
/**
 * \~english @brief Subtracts 1.
 * \~korean  @brief 1을 뺀다.
 */
static inline uint32_t kw_atomic_dec(kw_atomic_t *a) { return kw_atomic_sub(a, 1u); }

/* ---- bit arrays: `a` points to enough words for the bit index `bit`, bit 0 is the lowest of a[0] ---
 * 비트 배열에서 `a`는 비트 번호 `bit`까지 담을 수 있는 워드들을 가리킨다. 비트 0은 a[0]의 최하위 비트다. */
/**
 * \~english @brief Returns the bit, 0 or 1.
 * \~korean  @brief 비트 값 0 또는 1을 반환한다.
 */
static inline int kw_atomic_test_bit(const kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_get(&a[bit / 32]) >> (bit % 32)) & 1u;
}
/**
 * \~english @brief Sets the bit.
 * \~korean  @brief 비트를 설정한다.
 */
static inline void kw_atomic_set_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_or(&a[bit / 32], 1u << (bit % 32));
}
/**
 * \~english @brief Clears the bit.
 * \~korean  @brief 비트를 지운다.
 */
static inline void kw_atomic_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    (void)kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32)));
}
/**
 * \~english @brief Sets the bit.
 *           Returns its previous value, 0 or 1.
 * \~korean  @brief 비트를 설정하고 이전 값 0 또는 1을 반환한다.
 */
static inline int kw_atomic_test_and_set_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_or(&a[bit / 32], 1u << (bit % 32)) >> (bit % 32)) & 1u;
}
/**
 * \~english @brief Clears the bit.
 *           Returns its previous value, 0 or 1.
 * \~korean  @brief 비트를 지우고 이전 값 0 또는 1을 반환한다.
 */
static inline int kw_atomic_test_and_clear_bit(kw_atomic_t *a, uint32_t bit)
{
    return (kw_atomic_and(&a[bit / 32], ~(1u << (bit % 32))) >> (bit % 32)) & 1u;
}

#ifndef KW_MODULE_BUILD
/* ---- kernel and architecture only: not for drivers, subsystems or applications -------------------
 * 커널과 아키텍처 전용이다. 드라이버, 하위 시스템, 애플리케이션에서는 사용하지 않는다. */

/**
 * \~english @brief A "tas word" is 0 or 1.
 *           It is taken with kw_atomic_tas(), given back by its owner with kw_atomic_release(), and touched by nothing else. tas
 *           stores 1 only after it has read 0; that is why the release may be a plain store.
 * \~korean  @brief tas 워드는 0 또는 1이다.
 *           kw_atomic_tas()로 획득하고 소유자가 kw_atomic_release()로 돌려준다. 그 밖의 접근은 없다. tas는 0을 읽은 뒤에만 1을
 *           저장하므로 해제할 때는 일반 쓰기를 써도 된다.
 */
/**
 * \~english @brief Takes the word if it is free.
 *           Returns the old value: 0 = taken by this call. A full barrier.
 * \~korean  @brief 워드가 비어 있으면 획득한다.
 *           이전 값을 반환한다. 0이면 이번 호출이 획득했다. 전체 메모리 장벽 역할을 한다.
 */
#if KW_CFG_ATOMIC_BACKEND == KW_ATOMIC_NATIVE
static inline uint32_t kw_atomic_tas(uint32_t *word) { return __atomic_exchange_n(word, 1u, __ATOMIC_SEQ_CST); }
#else
uint32_t kw_atomic_tas(uint32_t *word);
#endif
/**
 * \~english @brief Gives a tas word back: everything written before is seen by the next owner.
 *           No barrier behind the store.
 * \~korean  @brief tas 워드를 돌려준다.
 *           그 전에 기록한 내용은 다음 소유자에게 모두 보인다. 저장 뒤에는 장벽이 없다.
 */
static inline void kw_atomic_release(uint32_t *word)
{
    kw_smp_mb();
    kw_arch_store(word, 0u);
}

/**
 * \~english @brief Lock words between cores: tas words again.
 *           The caller has interrupts masked from the acquire to the release. One core: the mask is the lock, and the word is not
 *           touched. Not recursive, first come is not always first served.
 *             kw_spin_acquire(word)  waits until the word is taken
 *             kw_spin_try(word)      one attempt; returns non-zero if it is taken
 *             kw_spin_release(word)  gives it back
 * \~korean  @brief 코어 간 잠금에도 tas 워드를 사용한다.
 *           호출자는 획득부터 해제까지 인터럽트를 막아야 한다. 단일 코어에서는 마스크가 잠금 역할을 하며 워드는 건드리지 않는다.
 *           재귀 잠금을 지원하지 않으며 먼저 요청한 순서대로 획득하리라는 보장은 없다. kw_spin_acquire(word)는 워드를 획득할
 *           때까지 기다린다. kw_spin_try(word)는 한 번만 시도하고 획득하면 0이 아닌 값을 반환한다. kw_spin_release(word)는 워드를
 *           돌려준다.
 */
#if KW_CFG_NUM_CORES > 1
void kw_spin_acquire(uint32_t *word);
#define kw_spin_try(word)     (kw_atomic_tas(word) == 0u)
#define kw_spin_release(word) kw_atomic_release(word)
#else
#define kw_spin_acquire(word) ((void)(word))
#define kw_spin_try(word)     ((void)(word), 1)
#define kw_spin_release(word) ((void)(word))
#endif
#endif /* !KW_MODULE_BUILD / KW_MODULE_BUILD가 아닌 경우 */

#endif /* KW_ATOMIC_H / KW_ATOMIC_H 끝 */
