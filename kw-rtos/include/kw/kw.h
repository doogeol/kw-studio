/**
 * @file
 * \~english @brief kw-rtos: SMP preemptive round-robin RTOS kernel.
 *           Public API.
 *
 *           Contexts named in the comments below:
 *             thread     a thread, with interrupts enabled and no spinlock held
 *             interrupt  an interrupt handler, or a thread with interrupts masked (kw_irq_lock(), kw_spin_lock())
 *             boot       between kw_kernel_init() and kw_kernel_start(), on the boot core
 *           any        all of them A call that may block takes a timeout: a number of ticks, KW_FOREVER, or KW_NO_WAIT for an
 *                      attempt that never blocks. Where blocking is not allowed such a call still does what is possible at once;
 *                      where it would have to wait it returns KW_EISR (or NULL, if it returns a pointer) and has changed nothing.
 *                      "Interrupt with KW_NO_WAIT" marks the calls for which that is useful. A semaphore, event flags object,
 *                      queue, stack or message queue may be destroyed, or its memory used for something else, as soon as a call
 *                      has returned with what it waited for, even if the call that gave it is still on its way back on another
 *                      core. No other call may use the object then or later. So it may live on the stack of the waiting thread.
 * \~korean  @brief kw-rtos의 SMP 선점형 라운드 로빈 RTOS 커널 공개 API다.
 *           아래 주석에서는 호출 환경을 다음과 같이 구분한다. thread는 인터럽트가 켜져 있고 spinlock을 잡지 않은 스레드다.
 *           interrupt는 인터럽트 핸들러 또는 kw_irq_lock(), kw_spin_lock()으로 인터럽트를 막은 스레드다. boot는 부트 코어에서
 *           kw_kernel_init()과 kw_kernel_start() 사이를 가리킨다. any는 이 모든 환경을 뜻한다. 대기할 수 있는 호출에는 타임아웃을
 *           지정한다. tick 수나 KW_FOREVER를 넘기고, 기다리지 않고 한 번만 시도하려면 KW_NO_WAIT를 넘긴다. 대기가 허용되지 않는
 *           환경에서도 즉시 할 수 있는 일은 처리한다. 기다려야 한다면 아무것도 바꾸지 않고 KW_EISR을 반환한다. 포인터를 반환하는
 *           함수는 이때 NULL을 반환한다. 이런 동작이 유용한 호출은 “Interrupt with KW_NO_WAIT”로 표시한다. 세마포어, 이벤트
 *           플래그 객체, 큐, 스택, 메시지 큐에서 기다리던 것을 얻고 호출이 반환되면 곧바로 객체를 없애거나 메모리를 다른 용도로
 *           써도 된다. 다른 코어에서 이를 건네준 호출이 아직 반환 중이어도 된다. 그 시점부터는 다른 호출이 이 객체를 사용하면 안
 *           된다. 따라서 대기 중인 스레드의 스택에 객체를 둘 수 있다.
 */
#ifndef KW_H
#define KW_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>           /* KW_OK, KW_E...: the result codes / KW_OK, KW_E... 결과 코드 */
#include <kw/linker.h>           /* KW_THIN / KW_THIN 매크로 */

#ifdef __cplusplus
extern "C" {
#endif

/* ---- time --------------------------------------------------------------
 * 시간 */
/**
 * \~english @brief A point in time or a duration in ticks (KW_CFG_TICK_HZ per second).
 *           Does not wrap.
 * \~korean  @brief 시점이나 기간을 tick 단위로 나타낸다(초당 KW_CFG_TICK_HZ).
 *           값이 순환하지 않는다.
 */
typedef uint64_t kw_tick_t;
/**
 * \~english @brief Timeouts: try only; wait without limit.
 * \~korean  @brief 타임아웃은 각각 한 번만 시도하거나 무한정 기다리라는 뜻이다.
 */
#define KW_NO_WAIT  0u
#define KW_FOREVER  0xFFFFFFFFu
/**
 * \~english @brief Milliseconds as a timeout in ticks, rounded up.
 * \~korean  @brief 밀리초를 tick 단위의 타임아웃으로 올림 변환한다.
 */
#define KW_MS(ms)   ((uint32_t)(((uint64_t)(ms) * KW_CFG_TICK_HZ + 999u) / 1000u))

/* ---- priorities / affinity ---------------------------------------------
 * 우선순위와 코어 선호도 */
/**
 * \~english @brief A smaller number is more urgent.
 * \~korean  @brief 숫자가 작을수록 우선순위가 높다.
 */
#define KW_PRIO_HIGHEST 0
#define KW_PRIO_LOWEST  (KW_CFG_PRIO_LEVELS - 1)
/**
 * \~english @brief Affinity: one bit per core a thread may run on.
 *           All cores or core n alone. By default, creation and explicit reassignment
 *           choose one allowed core by load. KW_CFG_SMP_AUTO_MIGRATE keeps the whole mask.
 * \~korean  @brief 스레드를 실행할 수 있는 코어마다 한 비트를 할당한다.
 *           각각 모든 코어와 코어 n만을 뜻한다. 기본적으로 생성 또는 재배치 시 부하가
 *           적은 코어 하나를 선택한다. KW_CFG_SMP_AUTO_MIGRATE를 켜면 마스크 전체를 유지한다.
 */
#define KW_AFFINITY_ANY 0xFFFFFFFFu
#define KW_CORE(n)      (1u << (n))

/* ---- intrusive list ----------------------------------------------------
 * 객체에 링크를 내장한 리스트 */
/**
 * \~english @brief Link of a circular list, and the list itself.
 *           Kernel use, like every member of the types below that has no other description: applications provide the memory and
 *           use the functions.
 * \~korean  @brief 원형 리스트의 링크와 리스트 자체다.
 *           아래 타입에서 별도 설명이 없는 멤버와 마찬가지로 커널이 사용한다. 애플리케이션은 메모리를 제공하고 함수로 접근한다.
 */
typedef struct kw_node {
    struct kw_node *next, *prev;
} kw_node_t;
typedef kw_node_t kw_list_t;

/**
 * \~english @brief An entry of the kernel's list of deadlines.
 *           Kernel use.
 * \~korean  @brief 커널이 관리하는 기한 목록의 항목이다.
 *           커널 내부에서 사용한다.
 */
struct kw_timeout {
    kw_node_t node;
    kw_tick_t deadline;
    uint8_t active;
    uint8_t kind;
};

struct kw_mutex;

/**
 * \~english @brief With one core a spinlock is the interrupt mask, and the running thread is one word.
 *           Built-in code then has the functions marked KW_THIN_UP in place (KW_THIN in kw/linker.h); with several cores, with
 *           KW_CFG_LOCK_STATS or KW_CFG_LOCK_DEBUG and for every loadable module they are ordinary functions.
 * \~korean  @brief 코어가 하나면 인터럽트 마스크가 spinlock 역할을 하고 실행 중인 스레드는 한 워드로 나타낸다.
 *           이때 내장 코드에는 KW_THIN_UP으로 표시한 함수가 호출 위치에 들어간다(kw/linker.h의 KW_THIN 참고). 코어가 여러
 *           개이거나 KW_CFG_LOCK_STATS 또는 KW_CFG_LOCK_DEBUG를 쓰면 일반 함수가 된다. 동적으로 불러오는 모듈에서도 항상 일반
 *           함수다.
 */
#if KW_CFG_NUM_CORES == 1 && !KW_CFG_LOCK_STATS && !KW_CFG_LOCK_DEBUG
#define KW_LOCKS_IN_PLACE 1
#define KW_THIN_UP KW_THIN
#else
#define KW_LOCKS_IN_PLACE 0
#define KW_THIN_UP
#endif

/* ---- thread ------------------------------------------------------------
 * 스레드 */
/**
 * \~english @brief Control block of a thread.
 *           The memory belongs to the thread from kw_thread_create() until kw_thread_join() has returned KW_OK.
 * \~korean  @brief 스레드 제어 블록이다.
 *           kw_thread_create()를 호출한 뒤 kw_thread_join()이 KW_OK를 반환할 때까지 이 메모리는 해당 스레드가 사용한다.
 */
typedef struct kw_thread {
    void *sp;                    /**<
         * \~english @brief saved context; owned by the port
         * \~korean  @brief 저장된 문맥은 포트가 관리한다
         */
    kw_node_t node;              /**<
         * \~english @brief ready queue or wait queue link
         * \~korean  @brief 준비 큐 또는 대기 큐 링크
         */
    struct kw_timeout timeout;
    kw_list_t *waitq;
    const char *name;
    void (*entry)(void *);
    void *arg;
    uint32_t *stack_base;
    uint32_t stack_size;
    uint32_t affinity;
    uint32_t wait_bits;
    void *wait_data;
    struct kw_mutex *blocked_on;
    struct kw_mutex *owned;
    int wait_result;
    uint16_t slice_left;
    uint8_t prio;                /**<
         * \~english @brief effective priority
         * \~korean  @brief 실제 적용되는 우선순위
         */
    uint8_t base_prio;           /**<
         * \~english @brief priority set by the application
         * \~korean  @brief 애플리케이션이 설정한 우선순위
         */
    uint8_t state;
    uint8_t cpu;
    uint8_t yield_req;
    uint8_t wait_opt;
    uint8_t suspend_req;
    uint8_t last_cpu;
    uint8_t rq;                  /**<
         * \~english @brief core whose run queue holds it while ready
         * \~korean  @brief 준비 상태일 때 이 스레드가 속한 실행 큐의 코어
         */
    uint8_t notify_wait;         /**<
         * \~english @brief blocked in kw_thread_notify_wait()
         * \~korean  @brief kw_thread_notify_wait()에서 대기 중
         */
    uint32_t *wait_counter;      /**<
         * \~english @brief waiter count to drop if it is aborted
         * \~korean  @brief 강제 종료 시 줄일 대기자 수
         */
    uint64_t run_cycles;         /**<
         * \~english @brief CPU time, in port cycle units
         * \~korean  @brief 포트의 사이클 단위로 나타낸 CPU 시간
         */
    uint32_t notify_bits;        /**<
         * \~english @brief pending direct notifications
         * \~korean  @brief 대기 중인 직접 알림
         */
    uint8_t sched_lock;          /**<
         * \~english @brief kw_sched_lock() nesting
         * \~korean  @brief kw_sched_lock() 중첩 횟수
         */
    uint8_t abort_req;           /**<
         * \~english @brief it is to end as soon as it can: KW_ABORT_* in the kernel
         * \~korean  @brief 가능한 즉시 종료해야 함(커널의 KW_ABORT_*)
         */
    uint16_t mutexes;            /**<
         * \~english @brief mutexes it owns, contended or not
         * \~korean  @brief 경합 여부와 관계없이 소유한 모든 mutex
         */
    void *user_data;             /**<
         * \~english @brief kw_thread_set_data()
         * \~korean  @brief kw_thread_set_data()로 설정한 값
         */
    void *poll_ev;               /**<
         * \~english @brief events registered by kw_poll()
         * \~korean  @brief kw_poll()이 등록한 이벤트
         */
    uint32_t poll_n;
    kw_list_t joinq;             /**<
         * \~english @brief threads waiting in kw_thread_join()
         * \~korean  @brief kw_thread_join()에서 기다리는 스레드
         */
    kw_node_t all_node;          /**<
         * \~english @brief link in the list of all threads
         * \~korean  @brief 전체 스레드 목록의 링크
         */
    uint32_t switches;           /**<
         * \~english @brief times scheduled in
         * \~korean  @brief 스케줄러가 실행 대상으로 선택한 횟수
         */
    uint32_t migrations;         /**<
         * \~english @brief times resumed on a different core
         * \~korean  @brief 다른 코어에서 실행을 재개한 횟수
         */
    kw_tick_t run_ticks;         /**<
         * \~english @brief ticks observed running (coarse CPU time)
         * \~korean  @brief 실행 중 관측한 tick 수(대략적인 CPU 시간)
         */
} kw_thread_t;

/**
 * \~english @brief Thread states as reported by kw_thread_state() / kw_thread_get_info().
 * \~korean  @brief kw_thread_state()와 kw_thread_get_info()가 보고하는 스레드 상태다.
 */
enum kw_thread_state {
    KW_THREAD_INACTIVE = 0,      /**<
         * \~english @brief never created
         * \~korean  @brief 생성된 적 없음
         */
    KW_THREAD_READY,             /**<
         * \~english @brief runnable, waiting for a core
         * \~korean  @brief 실행할 준비가 되어 코어를 기다리는 중
         */
    KW_THREAD_RUNNING,           /**<
         * \~english @brief executing on a core
         * \~korean  @brief 코어에서 실행 중
         */
    KW_THREAD_BLOCKED,           /**<
         * \~english @brief waiting on a kernel object
         * \~korean  @brief 커널 객체에서 대기 중
         */
    KW_THREAD_SUSPENDED,         /**<
         * \~english @brief stopped by kw_thread_suspend()
         * \~korean  @brief kw_thread_suspend()로 일시 중지됨
         */
    KW_THREAD_DEAD,              /**<
         * \~english @brief exited
         * \~korean  @brief 종료됨
         */
    KW_THREAD_SLEEPING           /**<
         * \~english @brief reported only: blocked on time alone
         * \~korean  @brief 시간만 기다리는 상태로 조회할 때만 표시함
         */
};

/**
 * \~english @brief Bytes of a copy of a thread's name, the final 0 included.
 *           A longer name is cut. All kernel calls that report a name copy it: the string itself may lie in a module that is
 *           unloaded meanwhile.
 * \~korean  @brief 스레드 이름의 복사본 크기다.
 *           끝의 0을 포함한 바이트 수이며 긴 이름은 잘린다. 이름을 반환하는 모든 커널 호출은 문자열을 복사한다. 그 사이에 원본
 *           문자열을 담은 모듈이 언로드될 수 있기 때문이다.
 */
#define KW_THREAD_NAME_LEN 16
/**
 * \~english @brief A copy of what the kernel knows about a thread: kw_thread_get_info(), kw_thread_list().
 * \~korean  @brief kw_thread_get_info()와 kw_thread_list()가 복사한 커널의 스레드 정보다.
 */
typedef struct kw_thread_info {
    const kw_thread_t *thread;   /**<
         * \~english @brief its address, as an identity: the thread may be gone later
         * \~korean  @brief 식별용 주소다.
         *           나중에는 스레드가 사라질 수 있다.
         */
    char name[KW_THREAD_NAME_LEN];          /**<
         * \~english @brief a copy, cut to fit; "" for a thread without a name
         * \~korean  @brief 크기에 맞춰 자른 이름의 복사본이다.
         *           이름이 없으면 ""이다.
         */
    uint8_t state;               /**<
         * \~english @brief enum kw_thread_state
         * \~korean  @brief enum kw_thread_state 값
         */
    uint8_t prio, base_prio;
    uint8_t cpu;                 /**<
         * \~english @brief core it runs on, else the last one (0xFF: none yet)
         * \~korean  @brief 실행 중인 코어 또는 마지막으로 실행한 코어(아직 없으면 0xFF)
         */
    uint8_t suspend_pending;     /**<
         * \~english @brief suspend requested while blocked
         * \~korean  @brief 대기 중에 일시 중지 요청을 받음
         */
    uint32_t affinity;           /**<
         * \~english @brief bit mask of the cores it may use
         * \~korean  @brief 사용할 수 있는 코어의 비트 마스크
         */
    uint32_t stack_size, stack_unused;      /**<
         * \~english @brief bytes; unused: never touched so far
         * \~korean  @brief 바이트 단위이며 unused는 한 번도 쓰지 않은 영역이다
         */
    uint32_t switches, migrations;          /**<
         * \~english @brief times scheduled in; times resumed on another core
         * \~korean  @brief 실행 대상으로 선택된 횟수와 다른 코어에서 실행을 재개한 횟수
         */
    kw_tick_t run_ticks;         /**<
         * \~english @brief ticks seen running
         * \~korean  @brief 실행 중 관측된 tick 수
         */
    uint64_t run_us;             /**<
         * \~english @brief CPU time in microseconds, as of its last context switch
         * \~korean  @brief 마지막 문맥 전환까지의 CPU 시간(마이크로초)
         */
} kw_thread_info_t;

/**
 * \~english @brief What a core does now: kw_core_get_info().
 * \~korean  @brief kw_core_get_info()로 조회한 코어의 현재 상태다.
 */
typedef struct kw_core_info {
    uint8_t online;              /**<
         * \~english @brief it has started scheduling
         * \~korean  @brief 스케줄링을 시작함
         */
    const kw_thread_t *current;  /**<
         * \~english @brief NULL when idle
         * \~korean  @brief 유휴 상태이면 NULL
         */
    char current_name[KW_THREAD_NAME_LEN];  /**<
         * \~english @brief a copy, cut to fit; "idle" when idle
         * \~korean  @brief 크기에 맞춰 자른 복사본이며 유휴 상태이면 "idle"
         */
    uint32_t switches;           /**<
         * \~english @brief context switches performed on this core
         * \~korean  @brief 이 코어에서 문맥을 전환한 횟수
         */
    uint32_t ready;              /**<
         * \~english @brief threads waiting in this core's run queue
         * \~korean  @brief 이 코어의 실행 큐에서 기다리는 스레드
         */
    kw_tick_t idle_ticks;        /**<
         * \~english @brief ticks spent in the idle thread
         * \~korean  @brief 유휴 스레드에서 보낸 tick 수
         */
} kw_core_info_t;

/* ---- kernel ------------------------------------------------------------
 * 커널 */
/**
 * \~english @brief Call once on the boot core before every other kernel call.
 * \~korean  @brief 다른 커널 함수를 호출하기 전에 부트 코어에서 한 번 호출한다.
 */
void kw_kernel_init(void);
/**
 * \~english @brief Call on EVERY core (boot core and each secondary) after kw_kernel_init().
 *           Starts scheduling on the calling core and never returns. No core schedules a thread before core 0 is here: the others
 *           wait for it, so core 0 can create its threads in peace.
 * \~korean  @brief kw_kernel_init() 뒤에 부트 코어와 모든 보조 코어에서 각각 호출한다.
 *           호출한 코어의 스케줄링을 시작하며 반환하지 않는다. 코어 0이 여기 도달할 때까지 다른 코어는 기다리고 어느 코어도
 *           스레드를 실행하지 않는다. 따라서 코어 0이 방해받지 않고 스레드를 생성할 수 있다.
 */
void kw_kernel_start(void);

/**
 * \~english @brief Ticks since boot.
 *           Takes no lock. Any context.
 * \~korean  @brief 부팅 후 경과한 tick 수다.
 *           잠금을 잡지 않으며 모든 환경에서 호출할 수 있다.
 */
kw_tick_t kw_tick_get(void);
/**
 * \~english @brief Milliseconds since boot, in steps of a tick.
 *           Any context.
 * \~korean  @brief 부팅 후 경과한 밀리초다.
 *           한 tick씩 증가하며 모든 환경에서 호출할 수 있다.
 */
uint64_t kw_uptime_ms(void);
/**
 * \~english @brief Time since boot in microseconds.
 *           Resolution is what the port's clock gives: a tick unless the board has a shared high-resolution clock. Any context.
 * \~korean  @brief 부팅 후 경과한 시간을 마이크로초로 반환한다.
 *           정밀도는 포트의 시계에 따라 달라진다. 보드에 공유 고해상도 시계가 없으면 한 tick 단위다. 모든 환경에서 호출할 수
 *           있다.
 */
uint64_t kw_time_us(void);
/**
 * \~english @brief Tickless only: the board's alarm interrupt calls this.
 * \~korean  @brief tickless 전용이다.
 *           보드의 알람 인터럽트에서 호출한다.
 */
void kw_alarm_isr(void);
/**
 * \~english @brief Tickless support, for ports that stop the periodic tick: ticks until the earliest timeout (KW_FOREVER if
 *           none), and "n ticks have passed" (call on the tick core instead of kw_tick_isr()).
 *           Timer callbacks that become due run inside kw_tick_advance(). Any context.
 * \~korean  @brief 주기적인 tick을 멈추는 포트를 위한 tickless 지원 함수다.
 *           첫 함수는 가장 이른 타임아웃까지 남은 tick 수(없으면 KW_FOREVER)를 반환한다. 둘째 함수는 n tick이 지났음을 알린다.
 *           tick 담당 코어에서 kw_tick_isr() 대신 호출한다. 실행 시각이 된 타이머 콜백은 kw_tick_advance() 안에서 실행한다. 모든
 *           환경에서 호출할 수 있다.
 */
uint32_t kw_tick_next_timeout(void);
void kw_tick_advance(uint32_t n);
/**
 * \~english @brief Spin for at least `usec` microseconds without giving up the CPU.
 *           A calibrated loop: it may take longer. Any context.
 * \~korean  @brief CPU를 양보하지 않고 최소 `usec` 마이크로초 동안 루프를 돈다.
 *           보정한 루프라 더 오래 걸릴 수 있다. 모든 환경에서 호출할 수 있다.
 */
void kw_busy_wait(uint32_t usec);

/* ---- interrupts and spinlocks ------------------------------------------
 * 인터럽트와 spinlock */
/**
 * \~english @brief Mask interrupts on the CALLING core only.
 *           Does not exclude other cores: use a spinlock for data shared across cores. kw_irq_lock() returns the state before,
 *           which goes to the matching kw_irq_unlock(). Pairs nest. A thread that was made ready meanwhile runs at the outermost
 *           unlock. Any context.
 * \~korean  @brief 호출한 코어에서만 인터럽트를 막는다.
 *           다른 코어의 접근은 막지 않으므로 코어 간 공유 데이터에는 spinlock을 쓴다. kw_irq_lock()이 반환한 이전 상태를 짝이
 *           되는 kw_irq_unlock()에 넘긴다. 중첩할 수 있다. 그사이 준비 상태가 된 스레드는 가장 바깥쪽 잠금을 풀 때 실행된다. 모든
 *           환경에서 호출할 수 있다.
 */
KW_THIN_UP uint32_t kw_irq_lock(void);
KW_THIN_UP void kw_irq_unlock(uint32_t key);
/**
 * \~english @brief Non-zero in an interrupt handler, 0 in a thread, masked or not.
 *           Any context.
 * \~korean  @brief 인터럽트 핸들러에서는 0이 아닌 값, 스레드에서는 인터럽트 마스크와 무관하게 0을 반환한다.
 *           모든 환경에서 호출할 수 있다.
 */
KW_THIN_UP int kw_is_in_isr(void);
/**
 * \~english @brief Spinlock: masks local interrupts and excludes other cores.
 *           Hold it only for a few instructions; a call that would block returns KW_EISR meanwhile. A zeroed object is an open
 *           lock. Not recursive. kw_spin_lock() returns the key for the matching kw_spin_unlock(). Any context.
 * \~korean  @brief spinlock은 현재 코어에서 인터럽트를 막고 다른 코어의 접근도 막는다.
 *           몇 개의 명령만 실행할 동안 유지한다. 그사이 대기가 필요한 호출은 KW_EISR을 반환한다. 0으로 채운 객체는 잠겨 있지
 *           않다. 재귀 잠금은 지원하지 않는다. kw_spin_lock()은 짝이 되는 kw_spin_unlock()에 넘길 키를 반환한다. 모든 환경에서
 *           호출할 수 있다.
 */
typedef struct kw_spinlock { uint32_t locked; } kw_spinlock_t;
KW_THIN_UP uint32_t kw_spin_lock(kw_spinlock_t *l);
KW_THIN_UP void kw_spin_unlock(kw_spinlock_t *l, uint32_t key);
/**
 * \~english @brief Scheduler lock: the calling thread is not preempted on its core until the matching unlock (nestable).
 *           Interrupts stay enabled; other cores keep scheduling. A thread that blocks gives its core away all the same. Thread
 *           context; no effect in an interrupt handler.
 * \~korean  @brief 스케줄러를 잠그면 짝이 되는 해제 호출까지 현재 코어에서 호출 스레드가 선점되지 않는다.
 *           중첩할 수 있다. 인터럽트는 계속 활성화되며 다른 코어는 스케줄링을 계속한다. 그래도 스레드가 대기하면 코어를 양보한다.
 *           스레드에서 사용한다. 인터럽트 핸들러에서는 효과가 없다.
 */
void kw_sched_lock(void);
void kw_sched_unlock(void);
/**
 * \~english @brief Tick interrupt entry; the port calls this on every core.
 * \~korean  @brief tick 인터럽트 진입점이다.
 *           포트가 각 코어에서 호출한다.
 */
void kw_tick_isr(void);
/**
 * \~english @brief Inter-processor interrupt entry; the architecture calls this on the core that was asked.
 * \~korean  @brief 프로세서 간 인터럽트 진입점이다.
 *           요청받은 코어에서 아키텍처 코드가 호출한다.
 */
void kw_ipi_isr(void);
/**
 * \~english @brief Bit mask of cores that have started scheduling.
 *           Any context.
 * \~korean  @brief 스케줄링을 시작한 코어의 비트 마스크다.
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_cores_online(void);
/**
 * \~english @brief What core number `core` does now.
 *           KW_OK, or KW_EINVAL for a core that does not exist. Any context.
 * \~korean  @brief 번호가 `core`인 코어의 현재 작업을 조회한다.
 *           성공하면 KW_OK, 없는 코어면 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_core_get_info(uint32_t core, kw_core_info_t *info);
/**
 * \~english @brief Cross-core call: run fn(arg) once on every online core in core_mask, with interrupts masked (interrupt context
 *           on the other cores), and return when all of them are done.
 *           Cores that are not online are left out. fn must be short and may use only what an interrupt handler may. One call at
 *           a time: a second caller waits. A caller that is aborted meanwhile ends when the call is complete, so arg may point
 *           into its stack. KW_OK; KW_EINVAL without fn or when no core of core_mask is online; KW_EISR. Thread context,
 *           interrupts enabled.
 * \~korean  @brief core_mask에 포함된 온라인 코어마다 인터럽트를 막고 fn(arg)를 한 번씩 실행한 뒤 모두 끝나면 반환한다.
 *           다른 코어에서는 인터럽트 문맥으로 실행한다. 오프라인 코어는 건너뛴다. fn은 짧아야 하며 인터럽트 핸들러에 허용된
 *           작업만 할 수 있다. 한 번에 한 호출만 실행하므로 두 번째 호출자는 기다린다. 실행 중 호출자에게 강제 종료 요청이 와도
 *           호출이 끝나야 종료되므로 arg는 호출자 스택을 가리켜도 된다. 성공하면 KW_OK, fn이 없거나 core_mask에 온라인 코어가
 *           없으면 KW_EINVAL을 반환한다. KW_EISR도 반환할 수 있다. 인터럽트를 켠 스레드에서 호출한다.
 */
int kw_smp_call(uint32_t core_mask, void (*fn)(void *), void *arg);
/**
 * \~english @brief Fatal error hook.
 *           The weak default stops the calling core with interrupts masked; an application may define its own, for a report and a
 *           reset. code:
 *             1  the stack of `thread` has overflowed
 *             2  kernel misuse: `thread` ends while others wait for a mutex it holds; or,
 *                with KW_CFG_LOCK_DEBUG and `thread` NULL, a broken lock discipline
 *             3  kw_heap_free() or kw_free() of something that is not an allocated block
 *             4  a CPU fault that kw_fault_hook() did not resolve (kw/kw_fault.h has the
 *                record)
 *             5  the chip lacks what the image was built for: atomic operations between
 *                cores, an MPU, or the core that takes the ticks or the device interrupts
 *             6  the start does not fit the image: no information block although
 *                KW_CFG_BOOT_REQUIRE_INFO asks for one, one that names more cores than the
 *                devicetree or a CPU clock other than KW_CFG_CPU_HZ (kw/boot.h), or the
 *                clock hook of the board has failed (kw/board_clock.h)
 *             7  a device that masters the bus did not confirm its stop and cannot be kept
 *                off the bus, while it may write a buffer that goes back to its owner
 *                (kw/drivers/mmc.h)
 *           thread: the thread concerned, or NULL. Any context; the kernel lock may be held, so it must not call the kernel.
 * \~korean  @brief 치명적 오류 처리 훅이다.
 *           기본 weak 구현은 인터럽트를 막고 호출한 코어를 정지시킨다. 애플리케이션에서 보고와 리셋용으로 직접 정의할 수도 있다.
 *           code 1은 `thread`의 스택 오버플로다. 2는 커널을 잘못 사용한 경우다. 다른 스레드가 기다리는 mutex를 소유한 채
 *           `thread`가 종료됐거나, KW_CFG_LOCK_DEBUG를 켰고 `thread`가 NULL이면 잠금 규칙을 어겼다는 뜻이다. 3은 할당된 블록이
 *           아닌 것을 kw_heap_free()나 kw_free()에 넘긴 경우다. 4는 kw_fault_hook()이 해결하지 못한 CPU 결함이다(기록은
 *           kw/kw_fault.h 참고). 5는 이미지가 요구하는 코어 간 원자 연산, MPU, tick이나 장치 인터럽트를 받을 코어 중 하나가 칩에
 *           없는 경우다. 6은 부팅 조건이 이미지와 맞지 않는 경우다. KW_CFG_BOOT_REQUIRE_INFO가 요구하는 정보 블록이 없거나,
 *           블록의 코어 수가 devicetree보다 많거나, CPU 클럭이 KW_CFG_CPU_HZ와 다르거나(kw/boot.h), 보드의 클럭 훅이 실패한
 *           경우다(kw/board_clock.h). 7은 버스 마스터 장치가 정지를 확인해 주지 않고 버스 접근도 차단할 수 없어 소유자에게 돌려줄
 *           버퍼에 쓸 수 있는 경우다(kw/drivers/mmc.h). thread는 해당 스레드 또는 NULL이다. 모든 환경에서 호출된다. 커널 잠금을
 *           잡고 있을 수 있으므로 커널을 호출하면 안 된다.
 */
void kw_fatal_hook(int code, kw_thread_t *thread);

/* ---- threads -----------------------------------------------------------
 * 스레드 */
/**
 * \~english @brief Create a thread that runs entry(arg) and ends when that returns.
 *           It is ready at once. name: kept as a pointer, may be NULL. stack: word-aligned buffer of stack_size bytes, at least 4
 *           * KW_ARCH_STACK_MIN_WORDS (kw/kw_arch.h): 128 on a Cortex-M without FPU, 288 with FPU, with KW_CFG_MPU_STACK_GUARD
 *           192 and 544, 256 on RISC-V. That is room for the saved registers and hardly more. prio: 0 = highest. affinity: bit
 *           mask of allowed cores, or KW_AFFINITY_ANY. KW_OK or KW_EINVAL. Any context; the time it takes grows with the stack,
 *           which is filled with a pattern.
 * \~korean  @brief entry(arg)를 실행하고 반환 시 종료하는 스레드를 만든다.
 *           즉시 준비 상태가 된다. name은 포인터로 보관하며 NULL이어도 된다. stack은 워드 경계에 정렬한 stack_size 바이트 버퍼로
 *           최소 4 * KW_ARCH_STACK_MIN_WORDS 바이트가 필요하다(kw/kw_arch.h). Cortex-M에서는 FPU가 없으면 128, 있으면 288이며
 *           KW_CFG_MPU_STACK_GUARD를 켜면 각각 192, 544다. RISC-V에서는 256이다. 이 크기는 레지스터를 저장하고 나면 여유가 거의
 *           없다. prio는 0이 가장 높다. affinity는 허용된 코어의 비트 마스크 또는 KW_AFFINITY_ANY다. KW_OK 또는 KW_EINVAL을
 *           반환한다. 모든 환경에서 호출할 수 있다. 스택을 패턴으로 채우므로 클수록 오래 걸린다.
 */
int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *),
                     void *arg, void *stack, uint32_t stack_size, uint8_t prio,
                     uint32_t affinity);
/**
 * \~english @brief The calling thread; in an interrupt handler the one it has interrupted.
 *           Any context.
 * \~korean  @brief 호출한 스레드를 반환한다.
 *           인터럽트 핸들러에서는 인터럽트로 중단된 스레드다. 모든 환경에서 호출할 수 있다.
 */
KW_THIN_UP kw_thread_t *kw_thread_self(void);
#if KW_LOCKS_IN_PLACE && !defined(KW_MODULE_BUILD)      /* the bodies for built-in code / 내장 코드용 함수 본문 */
#include <kw/kw_arch.h>
extern kw_thread_t *kw_cur_up;  /**<
     * \~english @brief the running thread.
     *           Kernel use: the kernel alone writes it
     * \~korean  @brief 실행 중인 스레드다.
     *           커널 전용이며 커널만 쓴다.
     */
KW_THIN_UP uint32_t kw_irq_lock(void) { return (uint32_t)kw_arch_irq_save(); }
KW_THIN_UP void kw_irq_unlock(uint32_t key) { kw_arch_irq_restore((kw_key_t)key); }
KW_THIN_UP int kw_is_in_isr(void) { return kw_arch_in_isr(); }
KW_THIN_UP uint32_t kw_spin_lock(kw_spinlock_t *l) { (void)l; return (uint32_t)kw_arch_irq_save(); }
KW_THIN_UP void kw_spin_unlock(kw_spinlock_t *l, uint32_t key) { (void)l; kw_arch_irq_restore((kw_key_t)key); }
KW_THIN_UP kw_thread_t *kw_thread_self(void) { return kw_cur_up; }      /* one aligned word: no mask
     * 정렬된 한 워드이므로 인터럽트를 막지 않는다 */
#endif
/**
 * \~english @brief Let the other ready threads of the same priority run first.
 *           Thread context; no effect in an interrupt handler.
 * \~korean  @brief 우선순위가 같은 다른 준비 스레드를 먼저 실행하게 한다.
 *           스레드에서 호출한다. 인터럽트 핸들러에서는 효과가 없다.
 */
void kw_thread_yield(void);
/**
 * \~english @brief Run a ready thread ahead of all priorities once on its assigned CPU.
 *           Valid from threads and kernel-aware ISRs. One request per CPU, no extension.
 *           The budget starts at dispatch, ends on yield, blocking, suspension or exit, and
 *           lasts at most floor(2 ms / tick) local ticks. IRQ masking and scheduler locks
 *           can delay the switch. The thread's priority and inherited priority are unchanged.
 *           KW_OK on acceptance, KW_EBUSY for an occupied slot, KW_EAGAIN if not ready,
 *           KW_ENODEV for an offline CPU, KW_EINVAL for NULL, inactive, dead or idle threads,
 *           KW_ENOTSUP below 500 Hz. Removing a queued thread cancels a pending request.
 * \~korean  @brief 준비된 스레드를 배정된 코어에서 모든 우선순위에 앞서 한 번 실행한다.
 *           스레드나 커널 API 사용이 가능한 ISR에서 요청한다. 코어당 한 건이며 연장하지 않는다.
 *           실행 시작부터 2ms 이내의 정수 틱 동안 적용하며 양보, 대기, 정지, 종료 시 해제한다.
 *           인터럽트 차단과 스케줄러 잠금은 전환을 늦출 수 있다. 기본 우선순위와 상속값은 유지한다.
 *           수락하면 KW_OK, 중복은 KW_EBUSY, 준비 전이면 KW_EAGAIN, 오프라인이면 KW_ENODEV,
 *           NULL, 미생성, 종료, 유휴 스레드는 KW_EINVAL, 500Hz 미만은 KW_ENOTSUP이다.
 *           실행 전 준비 큐에서 제거되면 예약은 취소된다.
 */
int kw_thread_preempt_once(kw_thread_t *t);
/**
 * \~english @brief Block the caller for `ticks` ticks (0: only yield; KW_FOREVER, the largest number: until kw_thread_wakeup()),
 *           or until the tick `deadline` (in the past: return at once).
 *           KW_OK, also when kw_thread_wakeup() ended it early, or KW_EISR. Thread context.
 * \~korean  @brief 호출자를 `ticks` tick 동안 또는 `deadline` tick까지 대기시킨다.
 *           0이면 실행권만 양보하고 최댓값 KW_FOREVER이면 kw_thread_wakeup()까지 기다린다. 기한이 지났으면 바로 반환한다.
 *           kw_thread_wakeup()으로 일찍 깬 경우도 KW_OK를 반환한다. KW_EISR도 반환할 수 있다. 스레드에서 호출한다.
 */
int kw_thread_sleep(uint32_t ticks);
int kw_thread_sleep_until(kw_tick_t deadline);
/**
 * \~english @brief End the calling thread.
 *           It must not hold a mutex that others wait for (kw_fatal_hook(2)). Does not return. Thread context.
 * \~korean  @brief 호출한 스레드를 종료한다.
 *           다른 스레드가 기다리는 mutex를 잡고 있으면 안 된다(kw_fatal_hook(2)). 반환하지 않는다. 스레드에서 호출한다.
 */
void kw_thread_exit(void);
/**
 * \~english @brief Change the priority set by the application.
 *           While the thread has inherited a more urgent one from the waiters of a mutex, it keeps that. KW_OK, or KW_EINVAL for
 *           no thread or no such level. Any context.
 * \~korean  @brief 애플리케이션에서 설정한 우선순위를 바꾼다.
 *           mutex 대기자에게서 더 높은 우선순위를 상속받은 동안에는 그 값을 유지한다. 성공하면 KW_OK, 스레드가 없거나 잘못된
 *           우선순위면 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_thread_set_priority(kw_thread_t *t, uint8_t prio);
/**
 * \~english @brief Stop a thread from running until kw_thread_resume().
 *           t == NULL: the caller (thread context). A blocked thread keeps waiting and is parked when it wakes up. Do not suspend
 *           a thread that holds a mutex or is inside kw_smp_call(): others wait until it goes on. KW_OK, KW_EINVAL for a thread
 *           that has ended, KW_EISR for NULL in an interrupt handler or with interrupts masked. Any context for other threads.
 * \~korean  @brief kw_thread_resume()까지 스레드의 실행을 멈춘다.
 *           t == NULL이면 호출한 스레드가 대상이다(스레드 문맥). 대기 중인 스레드는 계속 기다리다가 깨어날 때 멈춘다. mutex를
 *           잡고 있거나 kw_smp_call() 안에 있는 스레드는 멈추지 않는다. 실행을 재개할 때까지 다른 스레드가 기다리게 된다.
 *           성공하면 KW_OK, 이미 종료된 스레드면 KW_EINVAL, 인터럽트 핸들러에서 또는 인터럽트를 막은 상태에서 NULL을 넘기면
 *           KW_EISR을 반환한다. 다른 스레드를 대상으로 할 때는 모든 환경에서 호출할 수 있다.
 */
int kw_thread_suspend(kw_thread_t *t);
/**
 * \~english @brief Undo kw_thread_suspend(); no effect on a thread that is not suspended.
 *           KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief kw_thread_suspend()로 멈춘 스레드를 다시 실행한다.
 *           멈춘 상태가 아니면 효과가 없다. KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_thread_resume(kw_thread_t *t);
/**
 * \~english @brief Terminate another thread (or the caller), whatever it does: a wait it is in, or about to begin, ends with it.
 *           Mutexes it holds are NOT released: do not abort a thread inside a call of an eMMC, a flash, a bus or a file system,
 *           which holds one while it waits: the device stays locked for ever. A thread on another core, one that has interrupts
 *           masked and one inside kw_smp_call() still run for a moment: follow with kw_thread_join() before reusing the stack.
 *           The caller itself does not come back, unless it has interrupts masked: then it ends when it unmasks them. KW_OK, also
 *           if it had ended before; KW_EINVAL. Any context.
 * \~korean  @brief 다른 스레드나 호출자 자신을 작업과 관계없이 종료한다.
 *           진행 중이거나 시작 직전인 대기도 함께 끝난다. 소유한 mutex는 풀리지 않는다. eMMC, 플래시, 버스 또는 파일 시스템 호출
 *           안에서는 대기 중에도 mutex를 잡고 있으므로 스레드를 강제 종료하면 안 된다. 장치가 영구히 잠긴다. 다른 코어에서 실행
 *           중이거나 인터럽트를 막았거나 kw_smp_call() 안에 있는 스레드는 잠시 더 실행된다. 스택을 재사용하기 전에
 *           kw_thread_join()으로 종료를 확인한다. 자신을 종료하면 반환하지 않는다. 단, 인터럽트를 막은 상태라면 다시 허용할 때
 *           종료한다. 이미 종료된 경우를 포함해 KW_OK를 반환하며 KW_EINVAL도 반환할 수 있다. 모든 환경에서 호출할 수 있다.
 */
int kw_thread_abort(kw_thread_t *t);
/**
 * \~english @brief End a kw_thread_sleep() early; no effect on a thread that does not sleep.
 *           KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief kw_thread_sleep()을 일찍 끝낸다.
 *           잠들지 않은 스레드에는 효과가 없다. KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_thread_wakeup(kw_thread_t *t);
/**
 * \~english @brief One pointer per thread for the application, NULL in a new thread.
 *           Any context.
 * \~korean  @brief 애플리케이션이 쓸 수 있는 포인터가 스레드마다 하나씩 있다.
 *           새 스레드에서는 NULL이다. 모든 환경에서 호출할 수 있다.
 */
void kw_thread_set_data(kw_thread_t *t, void *data);
void *kw_thread_get_data(const kw_thread_t *t);
/**
 * \~english @brief Direct notification: every thread has 32 private notification bits, so an ISR or another thread can signal it
 *           without a semaphore or event object.
 *           Bits 0 to 30 are for the application. Bit 31 (0x80000000) belongs to the drivers: a driver call that waits for its
 *           interrupt consumes it. kw_thread_notify() sets bits: KW_OK or KW_EINVAL, any context. The owner waits for any of
 *           `mask`; the bits it receives are returned in *out (may be NULL) and cleared: KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EINVAL
 *           for an empty mask, KW_EISR. Thread context.
 * \~korean  @brief 각 스레드에는 전용 알림 비트 32개가 있어 ISR이나 다른 스레드가 세마포어나 이벤트 객체 없이 직접 신호를 보낼 수
 *           있다.
 *           비트 0~30은 애플리케이션용이다. 비트 31(0x80000000)은 드라이버용으로 인터럽트를 기다리는 드라이버 호출이 소비한다.
 *           kw_thread_notify()는 비트를 설정하고 KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다. 소유자는 `mask`의
 *           비트 중 하나라도 설정되기를 기다린다. 받은 비트는 *out에 돌려주고 지운다. out은 NULL이어도 된다. KW_OK, KW_ETIMEOUT,
 *           KW_EAGAIN, KW_EISR을 반환할 수 있고 마스크가 비었으면 KW_EINVAL을 반환한다. 대기는 스레드에서 호출한다.
 */
int kw_thread_notify(kw_thread_t *t, uint32_t bits);
int kw_thread_notify_wait(uint32_t mask, uint32_t timeout, uint32_t *out);
/**
 * \~english @brief Wait until a thread has ended and its stack and control block can be reused.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR; KW_EINVAL for the caller itself and for a thread that was never created.
 *           Thread context.
 * \~korean  @brief 스레드가 종료되어 스택과 제어 블록을 재사용할 수 있을 때까지 기다린다.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다. 호출자 자신이나 생성된 적 없는 스레드면 KW_EINVAL을
 *           반환한다. 스레드에서 호출한다.
 */
int kw_thread_join(kw_thread_t *t, uint32_t timeout);
/**
 * \~english @brief Core migration: change the set of cores a thread may run on.
 *           Takes effect immediately: a thread running on a core that is no longer allowed is moved off it. When a thread changes
 *           its own affinity (t == NULL), the call returns on an allowed core. KW_OK, KW_EINVAL if no core of this chip is
 *           allowed, KW_EISR for NULL in an interrupt handler, or with interrupts masked where the caller would have to move. Any
 *           context for other threads.
 * \~korean  @brief 스레드가 실행될 수 있는 코어 집합을 변경한다.
 *           즉시 적용하므로 현재 실행 중인 코어가 허용되지 않으면 스레드를 이동한다. 자신을 변경할 때(t == NULL)는 허용된
 *           코어에서 반환한다. 성공하면 KW_OK, 이 칩에 허용된 코어가 없으면 KW_EINVAL을 반환한다. 인터럽트 핸들러에서 NULL을
 *           넘기거나 인터럽트를 막은 상태에서 호출자가 이동해야 하면 KW_EISR을 반환한다. 다른 스레드를 대상으로 할 때는 모든
 *           환경에서 호출할 수 있다.
 */
int kw_thread_set_affinity(kw_thread_t *t, uint32_t affinity);
/**
 * \~english @brief The cores a thread may run on; 0 for NULL.
 *           The selected bit under the default policy, the allowed mask under automatic migration. Any context.
 * \~korean  @brief 기본 정책에서는 선택된 코어 한 비트를, 자동 이동 시에는 허용한 코어 마스크를 반환한다.
 *           NULL이면 0이다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_thread_get_affinity(const kw_thread_t *t);
/**
 * \~english @brief Pin a thread to one core (t == NULL: the caller).
 *           Otherwise like kw_thread_set_affinity().
 * \~korean  @brief 스레드를 코어 하나에 고정한다.
 *           t == NULL이면 호출자가 대상이다. 그 밖의 동작은 kw_thread_set_affinity()와 같다.
 */
int kw_thread_migrate(kw_thread_t *t, uint32_t core);
/**
 * \~english @brief enum kw_thread_state; KW_THREAD_INACTIVE for NULL.
 *           Any context.
 * \~korean  @brief enum kw_thread_state 값을 반환한다.
 *           NULL이면 KW_THREAD_INACTIVE다. 모든 환경에서 호출할 수 있다.
 */
int kw_thread_state(const kw_thread_t *t);
/**
 * \~english @brief Fill *info.
 *           KW_OK or KW_EINVAL. Any context; the search for the unused part of the stack takes time in proportion to it.
 * \~korean  @brief *info를 채운다.
 *           KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다. 스택의 미사용 영역을 찾는 시간은 그 영역의 크기에
 *           비례한다.
 */
int kw_thread_get_info(const kw_thread_t *t, kw_thread_info_t *info);
/**
 * \~english @brief Snapshot of all live threads, at most `max`; returns the number written to buf.
 *           Threads may end meanwhile: the fields are read in one moment, and then the unused part of each stack in short steps,
 *           for a thread that has ended as far as it was counted. Thread context.
 * \~korean  @brief 살아 있는 모든 스레드 중 최대 `max`개의 정보를 buf에 저장하고 기록한 개수를 반환한다.
 *           필드를 한 시점에 읽은 뒤 스택의 미사용 영역을 조금씩 나누어 확인한다. 그사이에 종료한 스레드는 확인한 만큼만
 *           집계한다. 스레드에서 호출한다.
 */
uint32_t kw_thread_list(kw_thread_info_t *buf, uint32_t max);
/**
 * \~english @brief The same for one thread, number `n` from 0 in the order of kw_thread_list(), for a caller without room for
 *           all.
 *           KW_OK; KW_ENOENT: there are not so many; KW_EINVAL: info is NULL. When a thread ends between two calls, the ones
 *           behind it move up by one: a loop may miss one. Thread context.
 * \~korean  @brief 전체 정보를 담을 공간이 없을 때 kw_thread_list()의 순서로 0부터 세어 `n`번째 스레드 하나만 같은 방식으로
 *           조회한다.
 *           성공하면 KW_OK, 해당 순번이 없으면 KW_ENOENT, info가 NULL이면 KW_EINVAL을 반환한다. 두 호출 사이에 스레드가 종료되면
 *           뒤의 순번이 하나씩 당겨지므로 반복 조회 중 하나를 놓칠 수 있다. 스레드에서 호출한다.
 */
int kw_thread_info_nth(uint32_t n, kw_thread_info_t *info);
/**
 * \~english @brief 1 if the thread owns a mutex, contended or not, else 0.
 *           One read, no lock: of the calling thread, or in the fault handler of the core that ran it, it is exact. Any context,
 *           fault handlers included.
 * \~korean  @brief 경합 여부와 관계없이 mutex를 소유하면 1, 아니면 0을 반환한다.
 *           잠금 없이 한 번만 읽는다. 호출 스레드 자신을 조회하거나 해당 스레드를 실행한 코어의 결함 핸들러에서 조회하면
 *           정확하다. 결함 핸들러를 포함한 모든 환경에서 호출할 수 있다.
 */
static inline int kw_thread_holds_mutex(const kw_thread_t *t) { return t->mutexes != 0u; }
/**
 * \~english @brief Bytes of the stack that were never touched (high-water mark).
 *           Any context.
 * \~korean  @brief 한 번도 사용하지 않은 스택의 바이트 수다(최대 사용량 기준).
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_thread_stack_unused(const kw_thread_t *t);
/**
 * \~english @brief Core the caller is running on right now (may change immediately after).
 *           Any context.
 * \~korean  @brief 현재 호출자가 실행 중인 코어다.
 *           바로 뒤에 바뀔 수 있다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_core_id(void);

/* ---- semaphore ---------------------------------------------------------
 * 세마포어 */
/**
 * \~english @brief A count of tokens between 0 and a maximum.
 * \~korean  @brief 토큰 수는 0부터 최댓값까지다.
 */
typedef struct kw_sem {
    kw_list_t waitq, pollq;
    uint32_t count, max;
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling: when 0, give and take do not need the kernel lock
         * \~korean  @brief 대기하거나 폴링하는 스레드 수다.
         *           0이면 토큰을 주고받을 때 커널 잠금이 필요 없다.
         */
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
} kw_sem_t;
/**
 * \~english @brief Start with `initial` tokens.
 *           max: 0 means no limit. Any context, while nobody uses the object; the same holds for every other ..._init().
 * \~korean  @brief 토큰 `initial`개로 시작한다.
 *           max가 0이면 제한이 없다. 아무도 객체를 사용하지 않을 때 모든 환경에서 호출할 수 있다. 다른 모든 ..._init()에도 같은
 *           조건이 적용된다.
 */
void kw_sem_init(kw_sem_t *s, uint32_t initial, uint32_t max);
/**
 * \~english @brief Take a token, waiting for one if there is none.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief 토큰 하나를 가져온다.
 *           없으면 기다린다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다. 스레드에서 호출하며 인터럽트에서는
 *           KW_NO_WAIT만 사용한다.
 */
int kw_sem_take(kw_sem_t *s, uint32_t timeout);
/**
 * \~english @brief Hand a token to the most urgent blocked taker, or add it to the count.
 *           KW_OK, or KW_EAGAIN if the count is at its maximum and nobody is blocked. Any context.
 * \~korean  @brief 토큰을 기다리는 스레드 중 우선순위가 가장 높은 스레드에 건네거나 토큰 수를 늘린다.
 *           성공하면 KW_OK, 토큰 수가 최댓값이고 기다리는 스레드가 없으면 KW_EAGAIN을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_sem_give(kw_sem_t *s);

/* ---- mutex (recursive, priority inheritance) ---------------------------
 * mutex(재귀 잠금과 우선순위 상속) */
/**
 * \~english @brief While others wait, the owner runs with the priority of the most urgent of them.
 *           Unlock hands the mutex to that one.
 * \~korean  @brief 대기자가 있으면 소유자는 그중 가장 높은 우선순위로 실행된다.
 *           잠금을 풀면 그 대기자에게 mutex를 넘긴다.
 */
typedef struct kw_mutex {
    kw_list_t waitq;
    kw_thread_t *owner;
    uint32_t nest;
    struct kw_mutex *next_owned;  /**<
         * \~english @brief owner's list of mutexes with waiters
         * \~korean  @brief 소유한 mutex 중 대기자가 있는 mutex 목록
         */
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
    uint8_t linked;              /**<
         * \~english @brief on the owner's list
         * \~korean  @brief 소유자의 목록에 포함됨
         */
} kw_mutex_t;
void kw_mutex_init(kw_mutex_t *m);
/**
 * \~english @brief Lock; the owner may lock again and then has to unlock as often.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread context; not in an interrupt handler, not even with KW_NO_WAIT.
 * \~korean  @brief mutex를 잠근다.
 *           소유자는 다시 잠글 수 있으며 잠근 횟수만큼 풀어야 한다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다.
 *           스레드에서만 호출한다. 인터럽트 핸들러에서는 KW_NO_WAIT를 써도 호출할 수 없다.
 */
int kw_mutex_lock(kw_mutex_t *m, uint32_t timeout);
/**
 * \~english @brief KW_OK, KW_EPERM if the caller is not the owner, KW_EISR in an interrupt handler.
 *           Thread context.
 * \~korean  @brief 성공하면 KW_OK, 호출자가 소유자가 아니면 KW_EPERM, 인터럽트 핸들러에서는 KW_EISR을 반환한다.
 *           스레드에서 호출한다.
 */
int kw_mutex_unlock(kw_mutex_t *m);
/**
 * \~english @brief 1 if no thread owns the mutex or waits for it, else 0.
 *           A thread that was handed the mutex and has not run since owns it. For whoever has made sure that nobody new comes and
 *           wants to know when the last one has left; a caller of kw_mutex_lock() whose time is up may still be on its way out.
 *           Any context.
 * \~korean  @brief mutex를 소유하거나 기다리는 스레드가 없으면 1, 아니면 0을 반환한다.
 *           mutex를 넘겨받고 아직 실행되지 않은 스레드도 소유자다. 새 접근을 막은 뒤 마지막 사용자가 떠났는지 확인할 때 쓴다.
 *           kw_mutex_lock()의 대기 시간이 끝난 호출자가 아직 반환 중일 수 있다. 모든 환경에서 호출할 수 있다.
 */
int kw_mutex_idle(kw_mutex_t *m);
/**
 * \~english @brief Takes the mutex away from `t`, however often `t` has locked it: the first waiter gets it, or it is free.
 *           Nothing happens if `t` does not own it. For a thread that a fault is about to end (kw_fault_end_thread() in
 *           kw/kw_fault.h) and for a mutex that guards nothing which the thread can have left half done; never for a thread that
 *           goes on. Any context.
 * \~korean  @brief `t`가 잠근 횟수와 관계없이 mutex를 회수한다.
 *           첫 대기자에게 넘기고 대기자가 없으면 잠금을 푼다. `t`가 소유자가 아니면 아무 일도 하지 않는다. 결함으로 종료할
 *           스레드(kw/kw_fault.h의 kw_fault_end_thread())에만 쓰고, 그 스레드가 미완성 상태로 남길 수 있는 데이터를 보호하는
 *           mutex에는 쓰지 않는다. 계속 실행할 스레드에는 절대 쓰지 않는다. 모든 환경에서 호출할 수 있다.
 */
void kw_mutex_abandon(kw_mutex_t *m, kw_thread_t *t);

/* ---- read-write lock ---------------------------------------------------
 * 읽기·쓰기 잠금 */
/**
 * \~english @brief Many readers or one writer.
 *           Waiting writers go first, so a stream of readers cannot starve them. Not recursive; no priority inheritance.
 * \~korean  @brief 여러 스레드가 함께 읽거나 한 스레드만 쓴다.
 *           대기 중인 쓰기를 우선해 읽기가 계속 들어와도 쓰기가 무한정 밀리지 않는다. 재귀 잠금과 우선순위 상속은 지원하지
 *           않는다.
 */
typedef struct kw_rwlock {
    kw_list_t rq, wq;
    uint32_t readers;
    kw_thread_t *writer;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
} kw_rwlock_t;
void kw_rwlock_init(kw_rwlock_t *l);
/**
 * \~english @brief Lock together with other readers, or alone.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread context; not in an interrupt handler.
 * \~korean  @brief 다른 읽기 스레드와 함께 잠그거나 단독으로 잠근다.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다. 스레드에서만 호출하며 인터럽트 핸들러에서는 호출하지 않는다.
 */
int kw_rwlock_read_lock(kw_rwlock_t *l, uint32_t timeout);
int kw_rwlock_write_lock(kw_rwlock_t *l, uint32_t timeout);
/**
 * \~english @brief Undo either.
 *           KW_OK, KW_EPERM if the caller cannot hold the lock (somebody else writes, or nobody holds it), KW_EISR in an
 *           interrupt handler. Thread context.
 * \~korean  @brief 읽기 또는 쓰기 잠금을 푼다.
 *           성공하면 KW_OK, 다른 스레드가 쓰는 중이거나 아무도 잠그지 않아 호출자가 잠금을 가질 수 없으면 KW_EPERM, 인터럽트
 *           핸들러에서는 KW_EISR을 반환한다. 스레드에서 호출한다.
 */
int kw_rwlock_unlock(kw_rwlock_t *l);

/* ---- condition variable ------------------------------------------------
 * 조건 변수 */
/**
 * \~english @brief Lets threads wait for a change of data that a mutex protects.
 * \~korean  @brief mutex로 보호한 데이터가 바뀔 때까지 스레드가 기다릴 수 있게 한다.
 */
typedef struct kw_cond {
    kw_list_t waitq;
    uint32_t nwait;              /**<
         * \~english @brief threads waiting: when 0, a signal has nothing to do
         * \~korean  @brief 대기 중인 스레드 수다.
         *           0이면 신호를 보내도 할 일이 없다.
         */
} kw_cond_t;
void kw_cond_init(kw_cond_t *c);
/**
 * \~english @brief Atomically release m, however often it is locked, and wait; m is held again on return, as often as before,
 *           also after a timeout.
 *           KW_OK, KW_ETIMEOUT; KW_EPERM if the caller does not own m, KW_EAGAIN with KW_NO_WAIT, KW_EISR: m was not released.
 *           Thread context.
 * \~korean  @brief 중첩 횟수와 관계없이 m을 풀고 대기를 시작하는 동작을 원자적으로 처리한다.
 *           타임아웃이 나도 반환 시에는 이전과 같은 횟수만큼 m을 다시 잠근 상태다. KW_OK 또는 KW_ETIMEOUT을 반환한다. m의
 *           소유자가 아니면 KW_EPERM, KW_NO_WAIT이면 KW_EAGAIN을 반환한다. KW_EISR을 포함한 이 세 경우에는 m을 풀지 않는다.
 *           스레드에서 호출한다.
 */
int kw_cond_wait(kw_cond_t *c, kw_mutex_t *m, uint32_t timeout);
/**
 * \~english @brief Wake the most urgent waiter, or all of them.
 *           Always KW_OK. Any context.
 * \~korean  @brief 우선순위가 가장 높은 대기자 또는 모든 대기자를 깨운다.
 *           항상 KW_OK를 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_cond_signal(kw_cond_t *c);
int kw_cond_broadcast(kw_cond_t *c);

/* ---- event flags -------------------------------------------------------
 * 이벤트 플래그 */
/**
 * \~english @brief 32 bits that threads can wait for.
 *           Options of kw_evt_wait(), combined with |:
 * \~korean  @brief 스레드가 기다릴 수 있는 32비트다.
 *           kw_evt_wait() 옵션은 | 연산자로 조합한다.
 */
#define KW_EVT_ANY   0x00u   /**<
     * \~english @brief wake when any requested bit is set
     * \~korean  @brief 요청한 비트 중 하나라도 설정되면 깨어난다
     */
#define KW_EVT_ALL   0x01u   /**<
     * \~english @brief wake when all requested bits are set
     * \~korean  @brief 요청한 비트가 모두 설정되면 깨어난다
     */
#define KW_EVT_CLEAR 0x02u   /**<
     * \~english @brief consume the bits that satisfied the wait
     * \~korean  @brief 대기 조건을 만족시킨 비트를 소비한다
     */
typedef struct kw_evt {
    kw_list_t waitq, pollq;
    uint32_t bits;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
} kw_evt_t;
void kw_evt_init(kw_evt_t *e);
/**
 * \~english @brief Set or clear bits.
 *           kw_evt_set() wakes every waiter that is satisfied now; the bits that waiters with KW_EVT_CLEAR received are cleared
 *           after all of them have looked. Always KW_OK. Any context.
 * \~korean  @brief 비트를 설정하거나 지운다.
 *           kw_evt_set()은 조건이 충족된 모든 대기자를 깨운다. KW_EVT_CLEAR를 지정한 대기자에게 전달한 비트는 모든 대기자가
 *           확인한 뒤 지운다. 항상 KW_OK를 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_evt_set(kw_evt_t *e, uint32_t bits);
int kw_evt_clear(kw_evt_t *e, uint32_t bits);
/**
 * \~english @brief Wait for `bits` as `opt` says.
 *           *out (may be NULL): those of them that were set. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR, KW_EINVAL for no bits.
 *           Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief `opt`에 따라 `bits`를 기다린다.
 *           설정된 비트를 *out에 저장한다. out은 NULL이어도 된다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있고 지정한
 *           비트가 없으면 KW_EINVAL을 반환한다. 스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만 사용한다.
 */
int kw_evt_wait(kw_evt_t *e, uint32_t bits, uint8_t opt, uint32_t timeout,
                uint32_t *out);

/* ---- message queue (fixed-size items, copied) --------------------------
 * 메시지 큐(고정 크기 항목을 복사) */
typedef struct kw_msgq {
    kw_list_t rq, sq, pollq;
    uint8_t *buf;
    uint32_t item, cap, count, head, tail;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
#if KW_CFG_MEM_STATS
    uint32_t most;               /**<
         * \~english @brief highest `count` so far
         * \~korean  @brief 지금까지의 `count` 최댓값
         */
#endif
} kw_msgq_t;
/**
 * \~english @brief buf: room for `cap` items of item_size bytes each.
 *           KW_OK; KW_EINVAL: buf is NULL, a number is 0, or that much memory cannot exist. The queue is then usable but has no
 *           room: it is always full and always empty.
 * \~korean  @brief buf에 item_size 바이트짜리 항목 `cap`개가 들어가야 한다.
 *           성공하면 KW_OK, buf가 NULL이거나 수치가 0이거나 필요한 메모리가 존재할 수 없는 크기이면 KW_EINVAL을 반환한다. 이때도
 *           큐는 사용할 수 있지만 공간이 없어 항상 가득 찬 동시에 비어 있다.
 */
int kw_msgq_init(kw_msgq_t *q, void *buf, uint32_t item_size, uint32_t cap);
/**
 * \~english @brief Copy an item in, waiting while the queue is full, or the oldest one out, waiting while it is empty.
 *           The copy is made with interrupts masked: keep items small. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread; interrupt
 *           with KW_NO_WAIT.
 * \~korean  @brief 큐가 가득 차면 기다렸다가 항목 하나를 복사해 넣고, 비었으면 기다렸다가 가장 오래된 항목을 복사해 꺼낸다.
 *           인터럽트를 막고 복사하므로 항목 크기를 작게 유지한다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다.
 *           스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만 사용한다.
 */
int kw_msgq_send(kw_msgq_t *q, const void *item, uint32_t timeout);
int kw_msgq_recv(kw_msgq_t *q, void *item, uint32_t timeout);
/**
 * \~english @brief Items in the queue.
 *           Any context.
 * \~korean  @brief 큐의 항목 수다.
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_msgq_count(kw_msgq_t *q);
/**
 * \~english @brief Bytes of an item, as given to kw_msgq_init().
 *           Any context.
 * \~korean  @brief kw_msgq_init()에 지정한 항목 하나의 바이트 수다.
 *           모든 환경에서 호출할 수 있다.
 */
static inline uint32_t kw_msgq_item_size(const kw_msgq_t *q) { return q->item; }
/**
 * \~english @brief Copy the oldest item and leave it there.
 *           KW_OK or KW_EAGAIN. Any context.
 * \~korean  @brief 가장 오래된 항목을 복사하고 큐에는 그대로 둔다.
 *           KW_OK 또는 KW_EAGAIN을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_msgq_peek(kw_msgq_t *q, void *item);
/**
 * \~english @brief Drop all items; blocked senders return KW_EAGAIN.
 *           Any context.
 * \~korean  @brief 모든 항목을 버린다.
 *           대기 중인 송신자는 KW_EAGAIN을 반환한다. 모든 환경에서 호출할 수 있다.
 */
void kw_msgq_purge(kw_msgq_t *q);

/* ---- fixed-block memory pool -------------------------------------------
 * 고정 크기 블록 메모리 풀 */
/**
 * \~english @brief Blocks of one size, taken and given back in constant time.
 * \~korean  @brief 같은 크기의 블록을 상수 시간에 가져오고 돌려준다.
 */
typedef struct kw_pool {
    void *free;
    uint32_t blk, nfree;         /**<
         * \~english @brief bytes per block; blocks that are free now
         * \~korean  @brief 블록당 바이트 수와 현재 빈 블록 수
         */
    kw_spinlock_t lock;          /**<
         * \~english @brief own lock: never the kernel lock
         * \~korean  @brief 전용 잠금만 쓰며 커널 잠금은 쓰지 않는다
         */
} kw_pool_t;
/**
 * \~english @brief mem: nblk * blk_size bytes, pointer-aligned.
 *           blk_size: a multiple of sizeof(void *), not 0. KW_OK; KW_EINVAL, also if nblk * blk_size does not fit the address
 *           space.
 * \~korean  @brief mem은 포인터 경계에 정렬한 nblk * blk_size 바이트 영역이다.
 *           blk_size는 0이 아닌 sizeof(void *)의 배수다. KW_OK 또는 KW_EINVAL을 반환한다. nblk * blk_size가 주소 공간을 넘어도
 *           KW_EINVAL이다.
 */
int kw_pool_init(kw_pool_t *p, void *mem, uint32_t blk_size, uint32_t nblk);
/**
 * \~english @brief A block, or NULL if none is free.
 *           Never blocks. Any context.
 * \~korean  @brief 빈 블록 하나를 반환한다.
 *           없으면 NULL이다. 기다리지 않는다. 모든 환경에서 호출할 수 있다.
 */
void *kw_pool_alloc(kw_pool_t *p);
/**
 * \~english @brief Give a block of this pool back; NULL does nothing.
 *           Any context.
 * \~korean  @brief 이 풀의 블록을 돌려준다.
 *           NULL이면 아무 일도 하지 않는다. 모든 환경에서 호출할 수 있다.
 */
void kw_pool_free(kw_pool_t *p, void *blk);

/* ---- software timer (callback runs in tick ISR context) ----------------
 * 소프트웨어 타이머(tick ISR 문맥에서 콜백 실행) */
/**
 * \~english @brief Calls a function once or periodically, or only counts.
 * \~korean  @brief 함수를 한 번 또는 주기적으로 호출하거나 횟수만 센다.
 */
typedef struct kw_timer {
    struct kw_timeout to;
    kw_list_t waitq;
    uint32_t status;             /**<
         * \~english @brief expirations since last status read
         * \~korean  @brief 마지막 상태 조회 이후 만료 횟수
         */
    void (*cb)(void *);
    void *arg;
    uint32_t period;
} kw_timer_t;
/**
 * \~english @brief cb(arg) is called at every expiry, in an interrupt handler and without a lock; it may use the timer itself.
 *           NULL: no call.
 * \~korean  @brief 만료될 때마다 인터럽트 핸들러에서 잠금 없이 cb(arg)를 호출한다.
 *           콜백은 이 타이머 자체를 사용해도 된다. NULL이면 호출하지 않는다.
 */
void kw_timer_init(kw_timer_t *t, void (*cb)(void *), void *arg);
/**
 * \~english @brief delay: ticks until first expiry (0 counts as 1).
 *           period: ticks between later ones, 0 = one-shot. A running timer starts anew. KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief delay는 첫 만료까지의 tick 수로 0은 1로 본다.
 *           period는 이후 만료 간격의 tick 수로 0이면 한 번만 만료된다. 실행 중인 타이머는 다시 시작한다. KW_OK 또는 KW_EINVAL을
 *           반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_timer_start(kw_timer_t *t, uint32_t delay, uint32_t period);
/**
 * \~english @brief No expiry after the return, but a callback that has begun on another core may still run.
 *           Wakes the threads in kw_timer_status_sync(). KW_OK or KW_EINVAL. Any context.
 * \~korean  @brief 반환 후에는 더 이상 만료되지 않지만 다른 코어에서 시작한 콜백이 계속 실행 중일 수 있다.
 *           kw_timer_status_sync()에서 기다리는 스레드를 깨운다. KW_OK 또는 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_timer_stop(kw_timer_t *t);
/**
 * \~english @brief Expirations since the last call (resets the count).
 *           Any context.
 * \~korean  @brief 직전 호출 이후 만료 횟수를 반환하고 0으로 초기화한다.
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_timer_status_get(kw_timer_t *t);
/**
 * \~english @brief Block until the timer expires at least once (or is stopped); returns the expiration count and resets it.
 *           Of several waiters the most urgent gets the count, the others 0. Returns at once if the count is not 0, if the timer
 *           does not run, and where blocking is not allowed. Thread context.
 * \~korean  @brief 타이머가 한 번 이상 만료되거나 정지할 때까지 기다린다.
 *           만료 횟수를 반환하고 0으로 초기화한다. 대기자가 여럿이면 우선순위가 가장 높은 스레드가 횟수를 받고 나머지는 0을
 *           받는다. 횟수가 0이 아니거나 타이머가 멈춰 있거나 대기할 수 없는 환경이면 즉시 반환한다. 스레드에서 호출한다.
 */
uint32_t kw_timer_status_sync(kw_timer_t *t);

/* ---- queue / FIFO / LIFO (pointer passing, unbounded) ------------------
 * 큐, FIFO, LIFO(포인터 전달, 개수 제한 없음) */
/**
 * \~english @brief Items are application buffers whose FIRST WORD is reserved for the kernel (it links the items).
 *           Nothing is copied.
 * \~korean  @brief 각 항목은 애플리케이션이 제공하는 버퍼다.
 *           첫 워드는 커널이 항목을 연결할 때 쓰도록 비워 둔다. 복사는 하지 않는다.
 */
typedef struct kw_queue {
    kw_list_t waitq, pollq;
    void *head, *tail;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
} kw_queue_t;
void kw_queue_init(kw_queue_t *q);
/**
 * \~english @brief Add an item at the end or at the front.
 *           It must not be in a queue already. Any context.
 * \~korean  @brief 항목을 맨 뒤나 맨 앞에 추가한다.
 *           이미 큐에 들어 있는 항목이면 안 된다. 모든 환경에서 호출할 수 있다.
 */
void kw_queue_append(kw_queue_t *q, void *item);
void kw_queue_prepend(kw_queue_t *q, void *item);
/**
 * \~english @brief Take the first item, waiting while there is none.
 *           NULL: none in time, or blocking is not allowed here. Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief 첫 항목을 꺼내며 없으면 기다린다.
 *           기한 안에 항목이 없거나 대기가 허용되지 않으면 NULL을 반환한다. 스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만
 *           사용한다.
 */
void *kw_queue_get(kw_queue_t *q, uint32_t timeout);
/**
 * \~english @brief The first item, which stays in the queue, or NULL.
 *           Any context.
 * \~korean  @brief 첫 항목을 큐에 그대로 두고 반환한다.
 *           없으면 NULL이다. 모든 환경에서 호출할 수 있다.
 */
void *kw_queue_peek(kw_queue_t *q);
/**
 * \~english @brief Take a given item out, wherever it is.
 *           KW_OK, or KW_EINVAL if it is not in the queue. The search masks interrupts. Any context.
 * \~korean  @brief 위치에 관계없이 지정한 항목을 꺼낸다.
 *           성공하면 KW_OK, 큐에 없으면 KW_EINVAL을 반환한다. 검색하는 동안 인터럽트를 막는다. 모든 환경에서 호출할 수 있다.
 */
int kw_queue_remove(kw_queue_t *q, void *item);
/**
 * \~english @brief Non-zero if there is no item.
 *           Any context.
 * \~korean  @brief 항목이 없으면 0이 아닌 값을 반환한다.
 *           모든 환경에서 호출할 수 있다.
 */
int kw_queue_is_empty(kw_queue_t *q);
/**
 * \~english @brief The same object under the names for one order: first in, first out; last in, first out.
 * \~korean  @brief 같은 객체에 꺼내는 순서에 따라 이름을 붙인다.
 *           FIFO는 먼저 넣은 항목부터, LIFO는 마지막에 넣은 항목부터 꺼낸다.
 */
typedef kw_queue_t kw_fifo_t;
typedef kw_queue_t kw_lifo_t;
#define kw_fifo_init(f)        kw_queue_init(f)
#define kw_fifo_put(f, item)   kw_queue_append(f, item)
#define kw_fifo_get(f, to)     kw_queue_get(f, to)
#define kw_lifo_init(l)        kw_queue_init(l)
#define kw_lifo_put(l, item)   kw_queue_prepend(l, item)
#define kw_lifo_get(l, to)     kw_queue_get(l, to)

/* ---- stack (LIFO of word-sized values, bounded) ------------------------
 * 스택(워드 크기 값의 LIFO, 용량 제한 있음) */
/**
 * \~english @brief Last in, first out; a blocked thread gets the next value directly.
 * \~korean  @brief 마지막에 넣은 값부터 꺼낸다.
 *           대기 중인 스레드는 다음 값을 바로 받는다.
 */
typedef struct kw_stack {
    kw_list_t waitq;
    uintptr_t *base;
    uint32_t cap, top;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
} kw_stack_t;
/**
 * \~english @brief buf: room for `cap` values.
 *           KW_OK, or KW_EINVAL as for kw_msgq_init().
 * \~korean  @brief buf에는 값 `cap`개가 들어가야 한다.
 *           kw_msgq_init()과 같이 KW_OK 또는 KW_EINVAL을 반환한다.
 */
int kw_stack_init(kw_stack_t *s, uintptr_t *buf, uint32_t cap);
/**
 * \~english @brief KW_OK, or KW_ENOMEM if it is full.
 *           Any context.
 * \~korean  @brief 성공하면 KW_OK, 가득 찼으면 KW_ENOMEM을 반환한다.
 *           모든 환경에서 호출할 수 있다.
 */
int kw_stack_push(kw_stack_t *s, uintptr_t value);
/**
 * \~english @brief The newest value in *value, waiting while there is none.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief 가장 최근 값을 *value에 넣는다.
 *           값이 없으면 기다린다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다. 스레드에서 호출하며 인터럽트에서는
 *           KW_NO_WAIT만 사용한다.
 */
int kw_stack_pop(kw_stack_t *s, uintptr_t *value, uint32_t timeout);

/* ---- pipe (byte stream) ------------------------------------------------
 * 파이프(바이트 스트림) */
/**
 * \~english @brief Bytes in order through a ring buffer; message borders are not kept.
 * \~korean  @brief 링 버퍼를 통해 바이트를 순서대로 전달한다.
 *           메시지 경계는 유지하지 않는다.
 */
typedef struct kw_pipe {
    kw_list_t rq, wq;
    uint8_t *buf;
    uint32_t size, count, head, tail;
    kw_spinlock_t lock;          /**<
         * \~english @brief protects this object's own state
         * \~korean  @brief 이 객체의 상태를 보호한다
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting or polling here
         * \~korean  @brief 여기서 대기하거나 폴링하는 스레드
         */
} kw_pipe_t;
/**
 * \~english @brief buf: `size` bytes.
 *           KW_OK, or KW_EINVAL as for kw_msgq_init().
 * \~korean  @brief buf는 `size` 바이트다.
 *           kw_msgq_init()과 같이 KW_OK 또는 KW_EINVAL을 반환한다.
 */
int kw_pipe_init(kw_pipe_t *p, void *buf, uint32_t size);
/**
 * \~english @brief Writes all `len` bytes, blocking while the pipe is full.
 *           Returns the number of bytes written, less than len only when the time was up or blocking is not allowed, or
 *           KW_ETIMEOUT (KW_EAGAIN with KW_NO_WAIT) if none could be written. Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief 파이프가 가득 차면 기다리며 `len` 바이트를 모두 쓴다.
 *           쓴 바이트 수를 반환하며 시간이 다 됐거나 대기가 허용되지 않을 때만 len보다 작을 수 있다. 한 바이트도 쓰지 못하면
 *           KW_ETIMEOUT(KW_NO_WAIT이면 KW_EAGAIN)을 반환한다. 스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만 사용한다.
 */
int kw_pipe_write(kw_pipe_t *p, const void *data, uint32_t len, uint32_t timeout);
/**
 * \~english @brief Blocks until at least one byte is available; returns bytes read (<= len), or KW_ETIMEOUT (KW_EAGAIN with
 *           KW_NO_WAIT), KW_ETIMEOUT also where blocking is not allowed.
 *           Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief 한 바이트 이상 읽을 수 있을 때까지 기다린다.
 *           읽은 바이트 수(<= len) 또는 KW_ETIMEOUT(KW_NO_WAIT이면 KW_EAGAIN)을 반환한다. 대기가 허용되지 않는 환경에서도
 *           KW_ETIMEOUT을 반환한다. 스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만 사용한다.
 */
int kw_pipe_read(kw_pipe_t *p, void *data, uint32_t len, uint32_t timeout);

/* ---- mailbox (synchronous, variable-size, addressed) -------------------
 * 메일박스(동기식, 가변 크기, 상대 지정 가능) */
/**
 * \~english @brief Where senders and receivers meet.
 *           It stores no message. The later of the two copies the message, all min(size, size) bytes at once, with interrupts
 *           masked and under the kernel lock: on this core no interrupt handler runs until it is done, and other cores wait where
 *           they need the kernel. The length has no limit, so it is the caller who bounds the interrupt latency. Send short
 *           messages; for much data send the address of a buffer (a block of a kw_pool_t) in one, and the receiver gives the
 *           block back.
 * \~korean  @brief 송신자와 수신자가 만나는 곳으로 메시지를 저장하지 않는다.
 *           나중에 도착한 쪽이 인터럽트를 막고 커널 잠금을 잡은 채 min(size, size) 바이트를 한 번에 복사한다. 끝날 때까지 이
 *           코어에서는 인터럽트 핸들러가 실행되지 않고 다른 코어는 커널이 필요할 때 기다린다. 길이 제한이 없으므로 호출자가
 *           인터럽트 지연 시간을 제한해야 한다. 메시지는 짧게 보낸다. 데이터가 많으면 버퍼(kw_pool_t의 블록) 주소를 메시지에 담아
 *           보내고 수신자가 블록을 돌려준다.
 */
typedef struct kw_mbox {
    kw_list_t txq, rxq;
} kw_mbox_t;
/**
 * \~english @brief One side's view of a message.
 *           It belongs to the kernel during the call.
 * \~korean  @brief 송신 또는 수신 한쪽에서 본 메시지다.
 *           호출 중에는 커널이 소유한다.
 */
typedef struct kw_mbox_msg {
    void *data;          /**<
         * \~english @brief put: data to send.
         *           get: receive buffer
         * \~korean  @brief put은 보낼 데이터, get은 수신 버퍼
         */
    uint32_t size;       /**<
         * \~english @brief put: bytes to send.
         *           get: buffer size in, bytes received out
         * \~korean  @brief put은 보낼 바이트 수, get은 입력 시 버퍼 크기, 출력 시 받은 바이트 수
         */
    uint32_t info;       /**<
         * \~english @brief application word carried with the message
         * \~korean  @brief 메시지와 함께 전달하는 애플리케이션용 워드
         */
    kw_thread_t *peer;   /**<
         * \~english @brief put: receiver wanted (NULL = any).
         *           get: sender wanted (NULL = any); actual sender out
         * \~korean  @brief put은 원하는 수신자, get은 원하는 송신자를 지정한다.
         *           NULL이면 누구나 가능하며 get은 실제 송신자를 돌려준다.
         */
} kw_mbox_msg_t;
void kw_mbox_init(kw_mbox_t *mb);
/**
 * \~english @brief Returns once a receiver has taken the message (rendezvous).
 *           On return msg->size is the number of bytes the receiver accepted. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR. Thread
 *           context; not in an interrupt handler.
 * \~korean  @brief 수신자가 메시지를 받으면 반환한다(랑데부).
 *           반환 시 msg->size는 수신자가 받아들인 바이트 수다. KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR을 반환할 수 있다.
 *           스레드에서만 호출하며 인터럽트 핸들러에서는 호출하지 않는다.
 */
int kw_mbox_put(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);
/**
 * \~english @brief Receives into msg->data.
 *           Results and context as above.
 * \~korean  @brief msg->data에 수신한다.
 *           반환값과 호출 환경은 위와 같다.
 */
int kw_mbox_get(kw_mbox_t *mb, kw_mbox_msg_t *msg, uint32_t timeout);

/* ---- poll: wait for any of several objects -----------------------------
 * poll로 여러 객체 중 하나라도 준비될 때까지 대기 */
/**
 * \~english @brief Kinds of objects: ready with a token, with an item, with a bit of interest set, with an item, when raised.
 * \~korean  @brief 객체 종류와 준비 조건이다.
 *           순서대로 토큰이 있을 때, 항목이 있을 때, 관심 비트가 하나라도 설정됐을 때, 항목이 있을 때, 신호가 올라갔을 때다.
 */
enum { KW_POLL_SEM = 1, KW_POLL_MSGQ, KW_POLL_EVT, KW_POLL_QUEUE, KW_POLL_SIGNAL };
/**
 * \~english @brief A flag with a value that exists only to be polled.
 * \~korean  @brief 폴링만을 위해 값을 담는 플래그다.
 */
typedef struct kw_poll_signal {
    kw_list_t pollq;
    uint32_t signaled;   /**<
         * \~english @brief not 0 from raise to reset
         * \~korean  @brief 신호를 올린 뒤 초기화할 때까지 0이 아니다
         */
    int result;          /**<
         * \~english @brief the value of the last raise
         * \~korean  @brief 마지막으로 신호를 올릴 때 지정한 값
         */
} kw_poll_signal_t;
/**
 * \~english @brief One object to wait for.
 *           It belongs to the kernel during kw_poll().
 * \~korean  @brief 기다릴 객체 하나다.
 *           kw_poll() 실행 중에는 커널이 소유한다.
 */
typedef struct kw_poll_event {
    kw_node_t node;
    kw_thread_t *poller; /**<
         * \~english @brief kernel use
         * \~korean  @brief 커널 내부용
         */
    void *obj;
    uint32_t arg;        /**<
         * \~english @brief KW_POLL_EVT: bits of interest (any)
         * \~korean  @brief KW_POLL_EVT에서 관심 있는 비트 중 하나라도 설정되면 된다
         */
    uint8_t type;
    uint8_t ready;       /**<
         * \~english @brief out: the object can be taken without blocking
         * \~korean  @brief 출력값으로, 기다리지 않고 객체를 가져올 수 있음을 나타낸다
         */
} kw_poll_event_t;
/**
 * \~english @brief type: KW_POLL_...; obj: the object; arg: see the member.
 *           Any context.
 * \~korean  @brief type은 KW_POLL_...
 *           값이고 obj는 대상 객체다. arg는 해당 멤버 설명을 참고한다. 모든 환경에서 호출할 수 있다.
 */
void kw_poll_event_init(kw_poll_event_t *ev, uint8_t type, void *obj, uint32_t arg);
/**
 * \~english @brief Wait until at least one of the n events is ready; their `ready` members say which.
 *           Does not consume anything: take from the ready objects with KW_NO_WAIT afterwards. KW_OK, KW_ETIMEOUT, KW_EAGAIN,
 *           KW_EISR, KW_EINVAL. Thread; interrupt with KW_NO_WAIT.
 * \~korean  @brief n개 이벤트 중 적어도 하나가 준비될 때까지 기다린다.
 *           어떤 이벤트인지는 `ready` 멤버로 확인한다. 아무것도 소비하지 않으므로 나중에 준비된 객체에서 KW_NO_WAIT로 가져온다.
 *           KW_OK, KW_ETIMEOUT, KW_EAGAIN, KW_EISR, KW_EINVAL을 반환할 수 있다. 스레드에서 호출하며 인터럽트에서는 KW_NO_WAIT만
 *           사용한다.
 */
int kw_poll(kw_poll_event_t *ev, uint32_t n, uint32_t timeout);
void kw_poll_signal_init(kw_poll_signal_t *s);
/**
 * \~english @brief Raise the signal with a value and wake its pollers (always KW_OK), or take it down.
 *           Any context.
 * \~korean  @brief 값과 함께 신호를 올려 폴링 중인 스레드를 깨우거나 신호를 내린다.
 *           올릴 때는 항상 KW_OK를 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_poll_signal_raise(kw_poll_signal_t *s, int result);
void kw_poll_signal_reset(kw_poll_signal_t *s);

/* ---- ring buffer (lock-free, one producer + one consumer) --------------
 * 링 버퍼(잠금 없음, 생산자 하나와 소비자 하나) */
/**
 * \~english @brief Bytes between two parties on any cores that never wait for each other.
 * \~korean  @brief 어느 코어에서든 서로 기다리지 않는 두 주체가 바이트를 주고받는다.
 */
typedef struct kw_ring {
    uint8_t *buf;
    uint32_t size;       /**<
         * \~english @brief power of two
         * \~korean  @brief 2의 거듭제곱
         */
    uint32_t head, tail; /**<
         * \~english @brief bytes ever put in and taken out: written by one side each
         * \~korean  @brief 지금까지 넣고 꺼낸 바이트 수다.
         *           각자 자기 쪽 값만 쓴다.
         */
} kw_ring_t;
/**
 * \~english @brief buf: `size` bytes, a power of two.
 *           KW_OK or KW_EINVAL.
 * \~korean  @brief buf는 `size` 바이트이며 크기는 2의 거듭제곱이다.
 *           KW_OK 또는 KW_EINVAL을 반환한다.
 */
int kw_ring_init(kw_ring_t *r, void *buf, uint32_t size);
/**
 * \~english @brief Copy in or out as many of `len` bytes as possible; returns how many.
 *           One producer calls kw_ring_put(), one consumer kw_ring_get(). Any context.
 * \~korean  @brief `len` 바이트 중 가능한 만큼 복사해 넣거나 꺼내고 복사한 바이트 수를 반환한다.
 *           생산자 하나가 kw_ring_put()을, 소비자 하나가 kw_ring_get()을 호출한다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_ring_put(kw_ring_t *r, const void *data, uint32_t len);
uint32_t kw_ring_get(kw_ring_t *r, void *data, uint32_t len);
/**
 * \~english @brief Bytes in the buffer now, 0 to its size.
 *           While the other side works, the producer may get too many, never too few: the space it computes is there. The
 *           consumer may get too few, never too many. For somebody else the number is an estimate: it counts what has gone
 *           through meanwhile. 0 is exact for everybody. Any context.
 * \~korean  @brief 현재 버퍼에 든 바이트 수로 0부터 버퍼 크기까지다.
 *           상대가 동작 중이면 생산자에게는 실제보다 많이 보일 수 있지만 적게 보이지는 않아 계산한 여유 공간은 보장된다.
 *           소비자에게는 적게 보일 수 있지만 많게 보이지는 않는다. 제삼자에게는 그사이에 통과한 양까지 센 추정값이다. 0은
 *           누구에게나 정확하다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_ring_used(const kw_ring_t *r);
/**
 * \~english @brief The consumer's way without a copy: hand the bytes in place to a FIFO or a DMA channel, then drop what it has
 *           taken.
 *           kw_ring_span() returns the address of the oldest byte and sets *len to the number of bytes that follow each other in
 *           memory from there: 0 if the ring is empty, fewer than kw_ring_used() where the contents go round the end of the
 *           buffer. They stay valid until the consumer drops them. kw_ring_skip() drops the `len` oldest bytes, or all if there
 *           are fewer, and returns how many. Consumer only, as kw_ring_get(). Any context.
 * \~korean  @brief 소비자는 복사 없이 버퍼의 데이터를 FIFO나 DMA 채널에 바로 넘기고 가져간 만큼 버릴 수 있다.
 *           kw_ring_span()은 가장 오래된 바이트의 주소를 반환하고 거기서부터 메모리에 연속된 바이트 수를 *len에 기록한다. 링이
 *           비면 0이고 데이터가 버퍼 끝을 넘어 처음으로 이어지면 kw_ring_used()보다 작다. 소비자가 버릴 때까지 데이터는 유효하다.
 *           kw_ring_skip()은 가장 오래된 `len` 바이트를 버린 뒤 버린 바이트 수를 반환한다. 그보다 적으면 전부 버린다.
 *           kw_ring_get()처럼 소비자만 사용한다. 모든 환경에서 호출할 수 있다.
 */
const void *kw_ring_span(const kw_ring_t *r, uint32_t *len);
uint32_t kw_ring_skip(kw_ring_t *r, uint32_t len);

/* ---- heap (variable-size blocks) ---------------------------------------
 * 힙(가변 크기 블록) */
/**
 * \~english @brief Blocks of any size, aligned to 8 bytes, out of one or more separate regions of RAM.
 *           The regions form one heap; a block lies in one of them. KW_CFG_HEAP_TLSF chooses the engine: 0 a list of the free
 *           blocks, 8 bytes per block, a time that grows with the number of free blocks; 1 TLSF, 4 bytes per block, a bounded
 *           time. Both search with local interrupts masked, under the lock of the heap and not under the kernel lock. For many
 *           objects of one size kw_pool_...() is better.
 * \~korean  @brief 하나 이상의 서로 분리된 RAM 영역에서 크기가 다양한 블록을 8바이트 경계에 맞춰 할당한다.
 *           여러 영역이 하나의 힙을 이루며 각 블록은 한 영역 안에 있다. KW_CFG_HEAP_TLSF로 방식을 고른다. 0이면 빈 블록 목록을
 *           사용하고 블록당 8바이트가 들며 빈 블록 수가 많을수록 시간이 더 걸린다. 1이면 TLSF를 사용하고 블록당 4바이트가 들며
 *           처리 시간에 상한이 있다. 두 방식 모두 현재 코어의 인터럽트를 막고 힙 잠금만 잡은 채 검색한다. 커널 잠금은 잡지
 *           않는다. 크기가 같은 객체가 많으면 kw_pool_...()이 더 적합하다.
 */
/**
 * \~english @brief First bytes of every region, written by the heap.
 *           Kernel use.
 * \~korean  @brief 각 영역의 시작 부분으로 힙이 기록한다.
 *           커널 내부용이다.
 */
struct kw_heap_region {
    struct kw_heap_region *next;
    uint32_t size;               /**<
         * \~english @brief bytes of the region, this structure included
         * \~korean  @brief 이 구조체를 포함한 영역의 바이트 수
         */
    uint32_t least_free;         /**<
         * \~english @brief in the first region, with KW_CFG_MEM_STATS
         * \~korean  @brief KW_CFG_MEM_STATS를 켰을 때 첫 영역에 있음
         */
};
/**
 * \~english @brief A heap.
 *           free_bytes may be read at any time; the rest is for the kernel.
 * \~korean  @brief 힙이다.
 *           free_bytes는 언제든 읽을 수 있다. 나머지는 커널 전용이다.
 */
typedef struct kw_heap {
    kw_list_t waitq;
    void *engine;                /**<
         * \~english @brief list: first free block; TLSF: its table
         * \~korean  @brief 목록 방식은 첫 빈 블록, TLSF는 관리 테이블
         */
    uint32_t free_bytes;         /**<
         * \~english @brief bytes that are free now, administration included
         * \~korean  @brief 관리용 공간을 포함한 현재 빈 바이트 수
         */
    uint32_t nwait;              /**<
         * \~english @brief threads waiting for memory
         * \~korean  @brief 메모리를 기다리는 스레드
         */
    kw_spinlock_t lock;          /**<
         * \~english @brief own lock for blocks and regions
         * \~korean  @brief 블록과 영역을 위한 전용 잠금
         */
    struct kw_heap_region *regions;      /**<
         * \~english @brief in the order in which they were added
         * \~korean  @brief 추가한 순서대로
         */
} kw_heap_t;
/**
 * \~english @brief Least size of a region, bytes.
 * \~korean  @brief 영역의 최소 크기(바이트)다.
 */
#define KW_HEAP_REGION_MIN 64u
/**
 * \~english @brief Bytes of a region that no block can use.
 *           KW_HEAP_OVERHEAD: those of the first region of a heap, where TLSF has its table; for the size of an array that
 *           becomes a heap. A module calls kw_heap_overhead(): it is not built for one engine.
 * \~korean  @brief 어떤 블록도 쓸 수 없는 영역 내 바이트 수다.
 *           KW_HEAP_OVERHEAD는 TLSF 테이블이 놓이는 힙의 첫 영역에서 이 크기를 나타낸다. 힙으로 쓸 배열의 크기를 정할 때
 *           사용한다. 모듈은 한 가지 방식에 맞춰 빌드되지 않으므로 kw_heap_overhead()를 호출한다.
 */
#if KW_CFG_HEAP_TLSF
#define KW_HEAP_REGION_OVERHEAD ((uint32_t)(2u * sizeof(void *) + 8u))
#define KW_HEAP_TLSF_ROWS \
    ((sizeof(void *) == 4u ? KW_CFG_HEAP_TLSF_MAX_LOG2 - 1u : 30u) - KW_CFG_HEAP_TLSF_SL_LOG2)
#define KW_HEAP_OVERHEAD \
    ((uint32_t)(KW_HEAP_REGION_OVERHEAD + \
                ((4u * sizeof(void *) + 4u + KW_HEAP_TLSF_ROWS * \
                  (4u + (sizeof(void *) << KW_CFG_HEAP_TLSF_SL_LOG2)) + 7u) & ~(size_t)7u)))
#else
#define KW_HEAP_REGION_OVERHEAD 16u
#define KW_HEAP_OVERHEAD KW_HEAP_REGION_OVERHEAD
#endif
/**
 * \~english @brief KW_HEAP_OVERHEAD of the firmware that runs, bytes.
 *           Any context.
 * \~korean  @brief 실행 중인 펌웨어의 KW_HEAP_OVERHEAD 값(바이트)이다.
 *           모든 환경에서 호출할 수 있다.
 */
uint32_t kw_heap_overhead(void);
/**
 * \~english @brief Prepare a heap.
 *           mem, size: its first region, aligned as it may be, as for kw_heap_add(); or NULL and 0: a heap that has no memory
 *           yet. KW_OK, or KW_EINVAL if the region is too small: KW_HEAP_OVERHEAD + KW_HEAP_REGION_MIN bytes from a multiple of 8
 *           are always enough. Thread or boot context.
 * \~korean  @brief 힙을 준비한다.
 *           mem과 size는 첫 영역을 지정한다. 정렬 조건은 kw_heap_add()와 같이 제한이 없다. NULL과 0을 넘기면 아직 메모리가 없는
 *           힙이 된다. 성공하면 KW_OK, 영역이 너무 작으면 KW_EINVAL을 반환한다. 8의 배수 주소에서 시작하는 KW_HEAP_OVERHEAD +
 *           KW_HEAP_REGION_MIN 바이트면 항상 충분하다. 스레드 또는 부팅 중에 호출한다.
 */
int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size);
/**
 * \~english @brief Give the heap one more region: `size` bytes at `mem`, any address, of which the whole multiples of 8 are used.
 *           It may be done while the heap is in use; waiting threads try again. A region is never taken out again. Regions that
 *           touch stay separate, and TLSF cuts one above 1 << KW_CFG_HEAP_TLSF_MAX_LOG2 bytes into several. KW_OK; KW_EINVAL, and
 *           nothing has changed: fewer than KW_HEAP_REGION_MIN bytes, too small for the table of TLSF as the first region, or it
 *           overlaps a region of this heap. Thread or boot context, also before kw_kernel_init().
 * \~korean  @brief 힙에 영역 하나를 추가한다.
 *           임의의 주소 `mem`에서 시작하는 `size` 바이트 중 8바이트 경계에 맞는 온전한 부분만 쓴다. 사용 중인 힙에도 추가할 수
 *           있고 기다리던 스레드는 다시 시도한다. 추가한 영역은 제거할 수 없다. 서로 맞닿은 영역도 별개로 유지하며 TLSF는 1 <<
 *           KW_CFG_HEAP_TLSF_MAX_LOG2 바이트보다 큰 영역을 여럿으로 나눈다. 성공하면 KW_OK를 반환한다. KW_HEAP_REGION_MIN
 *           바이트보다 작거나 첫 영역에 TLSF 테이블을 담을 수 없거나 이 힙의 영역과 겹치면 아무것도 바꾸지 않고 KW_EINVAL을
 *           반환한다. 스레드 또는 부팅 중에 호출하며 kw_kernel_init() 전에도 가능하다.
 */
int kw_heap_add(kw_heap_t *h, void *mem, uint32_t size);
/**
 * \~english @brief A block of `size` bytes.
 *           Blocks while memory is short, at most `timeout` ticks. NULL on failure and for size 0. Thread; interrupt with
 *           KW_NO_WAIT.
 * \~korean  @brief `size` 바이트 블록을 할당한다.
 *           메모리가 부족하면 최대 `timeout` tick까지 기다린다. 실패하거나 size가 0이면 NULL을 반환한다. 스레드에서 호출하며
 *           인터럽트에서는 KW_NO_WAIT만 사용한다.
 */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout);
/**
 * \~english @brief Give a block back; NULL does nothing.
 *           Something that is not an allocated block of this heap ends in kw_fatal_hook(3), and the heap has not changed; not
 *           every such pointer is recognised (doc/heap.md). Any context.
 * \~korean  @brief 블록을 돌려준다.
 *           NULL이면 아무 일도 하지 않는다. 이 힙이 할당한 블록이 아니면 힙을 변경하지 않고 kw_fatal_hook(3)을 호출한다. 잘못된
 *           포인터를 모두 감지하지는 못한다(doc/heap.md). 모든 환경에서 호출할 수 있다.
 */
void kw_heap_free(kw_heap_t *h, void *ptr);
/**
 * \~english @brief A block whose address is a multiple of `align`, a power of two.
 *           Never blocks. NULL on failure, for size 0 and for another `align`. Any context.
 * \~korean  @brief 주소가 `align`의 배수인 블록을 할당한다.
 *           `align`은 2의 거듭제곱이어야 한다. 기다리지 않는다. 실패하거나 size가 0이거나 `align`이 조건에 맞지 않으면 NULL을
 *           반환한다. 모든 환경에서 호출할 수 있다.
 */
void *kw_heap_alloc_aligned(kw_heap_t *h, uint32_t align, uint32_t size);
/**
 * \~english @brief Change the size of a block where it is, to at least 1 byte.
 *           KW_OK; KW_ENOMEM: there is no room, the block is as it was, and *old is the number of bytes that it can hold, less
 *           than `size`; KW_EINVAL, after kw_fatal_hook(3): no block. Any context.
 * \~korean  @brief 블록을 옮기지 않고 크기를 최소 1바이트 이상으로 바꾼다.
 *           성공하면 KW_OK를 반환한다. 공간이 없으면 블록을 그대로 두고 현재 담을 수 있는 바이트 수(`size` 미만)를 *old에 기록한
 *           뒤 KW_ENOMEM을 반환한다. 블록이 아니면 kw_fatal_hook(3)을 호출한 뒤 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수
 *           있다.
 */
int kw_heap_resize(kw_heap_t *h, void *ptr, uint32_t size, uint32_t *old);
/**
 * \~english @brief Change the size of a block, in place if possible, else as a new block with the old contents; the copy is made
 *           with interrupts as the caller has them.
 *           ptr NULL: allocates; size 0: frees and returns NULL. Never blocks. NULL on failure: the block is as it was. An
 *           alignment above 8 is lost. Any context.
 * \~korean  @brief 가능하면 제자리에서 블록 크기를 바꾸고, 안 되면 새 블록에 이전 내용을 복사한다.
 *           복사 중에는 호출자의 인터럽트 상태를 그대로 유지한다. ptr이 NULL이면 할당하고 size가 0이면 해제한 뒤 NULL을 반환한다.
 *           기다리지 않는다. 실패하면 기존 블록을 그대로 두고 NULL을 반환한다. 8보다 큰 정렬 조건은 유지되지 않는다. 모든
 *           환경에서 호출할 수 있다.
 */
void *kw_heap_realloc(kw_heap_t *h, void *ptr, uint32_t size);
/**
 * \~english @brief What kw_heap_info() reports.
 * \~korean  @brief kw_heap_info()가 보고하는 항목이다.
 */
struct kw_heap_info {
    uintptr_t base;              /**<
         * \~english @brief of the region; KW_HEAP_ALL: of the first one
         * \~korean  @brief 해당 영역 기준이며 KW_HEAP_ALL은 첫 영역 기준이다
         */
    uint32_t size;               /**<
         * \~english @brief bytes, administration included
         * \~korean  @brief 관리 공간을 포함한 바이트 수
         */
    uint32_t free_bytes;         /**<
         * \~english @brief free now, administration included
         * \~korean  @brief 관리 공간을 포함해 현재 비어 있는 양
         */
    uint32_t largest;            /**<
         * \~english @brief bytes of the largest free block; KW_HEAP_ALL: the largest request that succeeds now
         * \~korean  @brief 가장 큰 빈 블록의 바이트 수다.
         *           KW_HEAP_ALL이면 현재 성공할 수 있는 최대 요청 크기다.
         */
    uint32_t used_blocks;
    uint32_t free_blocks;
    uint32_t least_free;         /**<
         * \~english @brief KW_HEAP_ALL with KW_CFG_MEM_STATS: the lowest value of free_bytes so far; else free_bytes
         * \~korean  @brief KW_CFG_MEM_STATS를 켜고 KW_HEAP_ALL을 지정하면 지금까지의 free_bytes 최솟값, 그 밖에는 free_bytes
         */
};
/**
 * \~english @brief For `region`: all of them together.
 * \~korean  @brief `region`에 지정해 모든 영역을 한꺼번에 조회한다.
 */
#define KW_HEAP_ALL 0xFFFFFFFFu
/**
 * \~english @brief Describe region number `region`, 0, 1, ...
 *           in the order in which they were added, or KW_HEAP_ALL. KW_OK, or KW_EINVAL: no such region. It visits every block
 *           with interrupts masked: for finding sizes, not for a path with a deadline. Thread.
 * \~korean  @brief 추가한 순서대로 0, 1, ...
 *           번호를 붙인 `region` 영역이나 KW_HEAP_ALL을 조회한다. 성공하면 KW_OK, 해당 영역이 없으면 KW_EINVAL을 반환한다.
 *           인터럽트를 막고 모든 블록을 확인하므로 크기를 파악할 때 사용하고 처리 기한이 있는 경로에서는 쓰지 않는다. 스레드에서
 *           호출한다.
 */
int kw_heap_info(kw_heap_t *h, uint32_t region, struct kw_heap_info *out);
#if KW_CFG_MEM_STATS
/**
 * \~english @brief Only base, size, free_bytes and least_free of the whole heap; the other fields are 0.
 *           It visits no block: a few instructions per region, for a system that is at work. KW_OK, or KW_EINVAL: the heap has no
 *           memory yet. Any context.
 * \~korean  @brief 힙 전체의 base, size, free_bytes, least_free만 채우고 다른 필드는 0으로 둔다.
 *           블록을 순회하지 않고 영역마다 명령 몇 개만 실행해 가동 중인 시스템에서 쓸 수 있다. 성공하면 KW_OK, 힙에 아직 메모리가
 *           없으면 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_heap_marks(kw_heap_t *h, struct kw_heap_info *out);
#endif

#if KW_CFG_SYS_HEAP
/* ---- system heap: all RAM that the image leaves free (doc/heap.md) ------
 * 시스템 힙으로 이미지가 쓰고 남은 RAM 전체를 사용한다(doc/heap.md). */
#ifndef KW_MODULE_BUILD
/**
 * \~english @brief The heap behind kw_malloc(), ready after kw_kernel_init().
 *           A thread that wants to wait for memory calls kw_heap_alloc() on it.
 * \~korean  @brief kw_malloc()이 사용하는 힙이다.
 *           kw_kernel_init() 후에 준비된다. 메모리를 기다리려는 스레드는 이 힙에 kw_heap_alloc()을 호출한다.
 */
extern kw_heap_t kw_sys_heap;
/**
 * \~english @brief A block of `size` bytes, aligned to 8.
 *           NULL if nothing fits and for size 0. Never blocks. Any context.
 * \~korean  @brief 8바이트 경계에 맞춘 `size` 바이트 블록이다.
 *           맞는 공간이 없거나 size가 0이면 NULL을 반환한다. 기다리지 않는다. 모든 환경에서 호출할 수 있다.
 */
void *kw_malloc(uint32_t size);
/**
 * \~english @brief Give back a block of any of the calls here: as kw_heap_free().
 *           Any context.
 * \~korean  @brief 여기 있는 함수가 할당한 블록을 kw_heap_free()와 같은 방식으로 돌려준다.
 *           모든 환경에서 호출할 수 있다.
 */
void kw_free(void *ptr);
/**
 * \~english @brief n * size bytes, set to 0.
 *           NULL also if the product does not fit in 32 bits. Never blocks. Any context; the time grows with the size.
 * \~korean  @brief n * size 바이트를 0으로 채운다.
 *           곱이 32비트를 넘는 경우에도 NULL을 반환한다. 기다리지 않는다. 모든 환경에서 호출할 수 있고 크기가 클수록 오래 걸린다.
 */
void *kw_calloc(uint32_t n, uint32_t size);
/**
 * \~english @brief As kw_heap_realloc().
 * \~korean  @brief kw_heap_realloc()과 같다.
 */
void *kw_realloc(void *ptr, uint32_t size);
/**
 * \~english @brief As kw_heap_alloc_aligned().
 * \~korean  @brief kw_heap_alloc_aligned()와 같다.
 */
void *kw_malloc_aligned(uint32_t align, uint32_t size);
/**
 * \~english @brief A piece of RAM that the link of the image has left over.
 * \~korean  @brief 이미지를 링크한 뒤 남은 RAM의 일부다.
 */
struct kw_heap_piece {
    uint8_t *start, *end;        /**<
         * \~english @brief first address, and the first one behind it
         * \~korean  @brief 시작 주소와 끝 바로 다음 주소
         */
    uint16_t flags;              /**<
         * \~english @brief 0: it is in the system heap; else KW_HEAP_PIECE_...
         * \~korean  @brief 0이면 시스템 힙에 포함되며 그 외에는 KW_HEAP_PIECE_...
         *           값
         */
    uint8_t core;                /**<
         * \~english @brief KW_HEAP_PIECE_ONE_CORE: the core that reaches it
         * \~korean  @brief KW_HEAP_PIECE_ONE_CORE이면 이 영역에 접근할 수 있는 코어
         */
    uint8_t node;                /**<
         * \~english @brief number of the memory node, as the report counts
         * \~korean  @brief 보고서에서 매긴 메모리 노드 번호
         */
};
/**
 * \~english @brief Why a piece is not in the system heap: kw,heap = "off"; DMA cannot reach it; one core alone reaches it; it
 *           loses its contents in sleep.
 * \~korean  @brief 시스템 힙에서 제외되는 이유다.
 *           kw,heap = "off"이거나, DMA가 접근하지 못하거나, 한 코어만 접근할 수 있거나, 절전 중에 내용이 사라지는 경우다.
 */
#define KW_HEAP_PIECE_OFF      1u
#define KW_HEAP_PIECE_NO_DMA   2u
#define KW_HEAP_PIECE_ONE_CORE 4u
#define KW_HEAP_PIECE_SLEEP    8u
/**
 * \~english @brief The pieces of this image, made from its devicetree.
 *           The application may use those whose flags are not 0, for a heap of its own for example. One of a few bytes, or of
 *           none, is possible.
 * \~korean  @brief 이미지의 devicetree에서 만든 RAM 조각이다.
 *           flags가 0이 아닌 조각은 애플리케이션이 자체 힙 등의 용도로 쓸 수 있다. 크기가 몇 바이트뿐이거나 0인 조각도 있을 수
 *           있다.
 */
extern const struct kw_heap_piece kw_heap_pieces[];
extern const uint32_t kw_heap_npieces;
#endif
#if KW_CFG_MODULES
/**
 * \~english @brief The same calls for loadable modules, which get them by the names above.
 *           `self`: any address inside the module. The loader keeps the blocks of a module in a list and frees what is left when
 *           the module goes, so a block must be freed by its module, not by the firmware or another module. 8 bytes per block
 *           more. NULL also if `self` lies in no module. Any context. A block may hold a kernel object, a thread stack or an open
 *           file: when the module goes, the loader ends or cancels what it finds there, as in the .bss of the module. From the
 *           start of that on the calls give nothing more (NULL), and kw_mod_free() leaves the block to the loader. It does not
 *           look into memory that the module has from somewhere else, a heap or a pool of the firmware: an object there must be
 *           ended by the module itself, in exit() or before main() returns.
 * \~korean  @brief 동적으로 불러오는 모듈도 위 이름으로 같은 함수를 호출한다.
 *           `self`는 모듈 안의 임의 주소다. 로더는 모듈의 블록을 목록으로 관리하다가 언로드 시 남은 블록을 해제한다. 따라서
 *           블록은 해당 모듈이 직접 해제해야 하며 펌웨어나 다른 모듈이 해제하면 안 된다. 블록당 8바이트가 더 든다. `self`가 어떤
 *           모듈에도 속하지 않으면 NULL을 반환한다. 모든 환경에서 호출할 수 있다. 블록에 커널 객체, 스레드 스택, 열린 파일이 있을
 *           수 있다. 언로드할 때 로더는 모듈의 .bss에서처럼 블록에 있는 작업도 종료하거나 취소한다. 이 과정이 시작되면 더 이상
 *           할당하지 않고 NULL을 반환하며 kw_mod_free()는 블록 처리를 로더에 맡긴다. 로더는 펌웨어의 힙이나 풀 등에서 따로 얻은
 *           메모리를 검사하지 않는다. 그 안의 객체는 모듈이 exit()에서 또는 main() 반환 전에 직접 종료해야 한다.
 */
void *kw_mod_malloc(uint32_t size, const void *self);
void kw_mod_free(void *ptr);
void *kw_mod_calloc(uint32_t n, uint32_t size, const void *self);
void *kw_mod_realloc(void *ptr, uint32_t size, const void *self);
void *kw_mod_malloc_aligned(uint32_t align, uint32_t size, const void *self);
#ifdef KW_MODULE_BUILD
#define KW_MOD_SELF_ static const uint8_t kw_self_ = 0
static inline void *kw_malloc(uint32_t size) { KW_MOD_SELF_; return kw_mod_malloc(size, &kw_self_); }
static inline void kw_free(void *ptr) { kw_mod_free(ptr); }
static inline void *kw_calloc(uint32_t n, uint32_t size) { KW_MOD_SELF_; return kw_mod_calloc(n, size, &kw_self_); }
static inline void *kw_realloc(void *ptr, uint32_t size) { KW_MOD_SELF_; return kw_mod_realloc(ptr, size, &kw_self_); }
static inline void *kw_malloc_aligned(uint32_t align, uint32_t size)
{
    KW_MOD_SELF_;
    return kw_mod_malloc_aligned(align, size, &kw_self_);
}
#endif
#endif
#endif

#if KW_CFG_MODULES
/* ---- for the module loader: clean up a memory range [lo, hi) -----------
 * 모듈 로더용 메모리 범위 [lo, hi) 정리 */
/**
 * \~english @brief Number of threads that still have to do with the range:
 *             - those whose control block or stack lies in it, until they are both dead
 *               and off their core;
 *             - other threads inside a blocking call on an object in it: still waiting,
 *               or woken (or timed out) and not yet back from the kernel's last access to
 *               the object.
 *           flags bit 0: end those of the first kind, never the caller. A thread that owns a mutex, contended or not, is not
 *           ended before it has released it, and one that runs on another core a moment later. So repeat the call every tick
 *           until it returns 0. The other bits are 0. Not seen: a thread that owns a mutex or a read-write lock of the range, or
 *           that calls an object of the range without waiting. Thread context.
 * \~korean  @brief 이 범위와 아직 관련 있는 스레드 수를 반환한다.
 *           제어 블록이나 스택이 범위 안에 있는 스레드는 종료되고 코어에서 내려올 때까지 센다. 그 밖에 범위 안의 객체에서
 *           대기하는 호출에 들어간 스레드도 센다. 아직 기다리는 중이거나, 깨어났거나 시간이 다 됐지만 커널이 객체에 마지막으로
 *           접근한 뒤 복귀하지 않은 경우다. flags의 비트 0을 설정하면 첫 유형의 스레드를 종료하되 호출자는 제외한다. 경합 여부와
 *           관계없이 mutex를 소유하면 풀 때까지 종료하지 않고 다른 코어에서 실행 중이면 조금 뒤에 종료한다. 따라서 0을 반환할
 *           때까지 매 tick마다 호출한다. 나머지 비트는 0이다. 범위 안의 mutex나 읽기·쓰기 잠금을 소유한 스레드, 범위 안의 객체를
 *           대기 없이 호출하는 스레드는 감지하지 못한다. 스레드에서 호출한다.
 */
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags);
/**
 * \~english @brief On return no timer whose object or callback lies in the range is armed, and no callback of the range runs on
 *           any core.
 *           Returns the number of timers stopped. Threads that waited for one of them in kw_timer_status_sync() are woken and do
 *           not touch it again. Thread context; spins while timer callbacks run on other cores.
 * \~korean  @brief 반환 시 객체나 콜백이 해당 범위에 있는 타이머는 모두 해제되어 있고 해당 범위의 콜백은 어느 코어에서도 실행되지
 *           않는다.
 *           멈춘 타이머 수를 반환한다. kw_timer_status_sync()에서 그중 하나를 기다리던 스레드는 깨어나며 타이머에 다시 접근하지
 *           않는다. 스레드에서 호출한다. 다른 코어에서 타이머 콜백이 실행되는 동안에는 루프를 돌며 기다린다.
 */
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_H / KW_H 끝 */
