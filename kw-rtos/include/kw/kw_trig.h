/**
 * @file
 * \~english @brief kw-rtos triggers: work that runs in step with a frame, such as the vertical sync of a display.
 *
 *           A trigger counts frames. The interrupt handler of its source calls kw_trig_fire(); the frame number goes up by one,
 *           and what is due in that frame runs in a fixed order:
 *
 *             1. ISR stage, inside kw_trig_fire():  jobs with KW_TRIG_F_FIRST, the first n_hard entries of the standing list, the
 *                                                   other jobs. Modes ISR, NOTIFY, SEM and WORK
 *             2. soft stage, after the ISR stage:   the same with mode SOFT and the last n_soft entries of the list
 *             3. threads, by their priority
 *
 *           The standing list (kw_trig_set_t) is constant data of the application and is replaced as a whole, between two frames.
 *           A job (kw_trig_job_t) belongs to its caller and is posted for a frame number, once or repeated.
 *
 *           Frames are not time: when the source stops or changes its rate, so do they. Frame numbers have 32 bits and pass zero
 *           after about 207 days at 240 Hz: compare them by their difference, (int32_t)(a - b) < 0, never with a < b.
 *
 *           No function may be called from an interrupt that is more urgent than KW_CFG_KERNEL_IRQ_PRIO (kw/kw_arch.h). The names
 *           of the contexts (thread, interrupt, boot, any) are those of kw/kw.h. Component trig, KW_CFG_TRIG=1.
 *
 *           The soft stage needs KW_CFG_TRIG_SOFT=1 and a spare interrupt line that no hardware uses: a devicetree node with
 *           compatible "kw,trig-soft", the label trig_soft and an `interrupts` property. The line has to be less urgent than
 *           every line whose handler calls kw_trig_fire(), and is best the least urgent of all. Then the stage runs behind every
 *           handler and before every thread, with two costs: a tick waits for the end of the stage, which must therefore be
 *           shorter than a tick, and so does a call from another core.
 *
 *           What the application may rely on in every build with a soft stage: SOFT work runs on the core of kw_trig_fire() after
 *           the ISR stage of its frame. If it has not started when the next frame does, it is dropped and reported, or with
 *           KW_TRIG_F_RUN_LATE it runs one frame late. A frame may start in the middle of a function of the soft stage, which
 *           goes on afterwards.
 * \~korean  @brief kw-rtos 트리거는 디스플레이 수직 동기처럼 프레임에 맞춰 작업을 실행한다.
 *           트리거는 프레임 수를 센다. 발생원의 인터럽트 핸들러가 kw_trig_fire()를 호출하면 프레임 번호가 하나 증가하고 그
 *           프레임의 작업을 정해진 순서로 실행한다. 1. kw_trig_fire() 안의 ISR 단계에서는 KW_TRIG_F_FIRST가 설정된 작업, 상시
 *           목록의 앞쪽 n_hard개 항목, 나머지 작업 순으로 실행한다. ISR, NOTIFY, SEM, WORK 모드가 해당한다. 2. ISR 뒤의 소프트
 *           단계에서는 SOFT 모드와 목록 끝의 n_soft개 항목을 같은 순서로 처리한다. 3. 스레드는 우선순위에 따라 실행한다. 상시
 *           목록(kw_trig_set_t)은 애플리케이션의 상수 데이터로 두 프레임 사이에 통째로 교체한다. 작업(kw_trig_job_t)은 호출자의
 *           소유이며 프레임 번호를 지정해 한 번 또는 반복 실행하도록 등록한다. 프레임은 시간이 아니다. 발생원이 멈추거나 속도가
 *           바뀌면 프레임도 그대로 따른다. 프레임 번호는 32비트로 240 Hz에서 약 207일 후 0을 지난다. 비교할 때는 반드시 차이를
 *           이용해 (int32_t)(a - b) < 0으로 검사하고 a < b는 쓰지 않는다. KW_CFG_KERNEL_IRQ_PRIO보다 우선순위가 높은
 *           인터럽트에서는 어떤 함수도 호출하면 안 된다(kw/kw_arch.h). 호출 환경의 이름(thread, interrupt, boot, any)은 kw/kw.h와
 *           같다. trig 구성 요소이며 KW_CFG_TRIG=1로 켠다. 소프트 단계에는 KW_CFG_TRIG_SOFT=1과 하드웨어에서 쓰지 않는 여분의
 *           인터럽트 라인이 필요하다. devicetree 노드의 compatible은 "kw,trig-soft", 레이블은 trig_soft이며 `interrupts` 속성이
 *           있어야 한다. 이 라인은 핸들러가 kw_trig_fire()를 호출하는 모든 라인보다 우선순위가 낮아야 하며 전체에서 가장 낮게
 *           두는 것이 좋다. 그러면 모든 핸들러 뒤, 모든 스레드 앞에서 실행된다. 이때 tick이 단계 종료를 기다리므로 소프트 단계가
 *           한 tick보다 짧아야 하며 다른 코어의 호출도 종료를 기다린다. 소프트 단계가 있는 모든 빌드에서 SOFT 작업은 해당
 *           프레임의 ISR 단계가 끝난 뒤 kw_trig_fire()를 실행한 코어에서 실행된다. 다음 프레임이 시작될 때까지 시작하지 못하면
 *           버리고 보고한다. KW_TRIG_F_RUN_LATE가 있으면 한 프레임 늦게 실행한다. 소프트 단계의 함수 실행 도중 프레임이 시작될 수
 *           있으며 이 함수는 그 뒤에 계속 실행된다.
 */
#ifndef KW_TRIG_H
#define KW_TRIG_H

#include <kw/kw.h>
#include <kw/kw_work.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct kw_trig kw_trig_t;
typedef struct kw_trig_job kw_trig_job_t;
struct kw_trig_ctx;

/**
 * \~english @brief What an entry does (kw_trig_ent_t.mode).
 * \~korean  @brief 항목의 동작을 정한다(kw_trig_ent_t.mode).
 */
enum {
    KW_TRIG_ISR,                /**<
         * \~english @brief calls fn in the ISR stage
         * \~korean  @brief ISR 단계에서 fn 호출
         */
    KW_TRIG_SOFT,               /**<
         * \~english @brief calls fn in the soft stage.
         *           KW_CFG_TRIG_SOFT=0: not there
         * \~korean  @brief 소프트 단계에서 fn 호출.
         *           KW_CFG_TRIG_SOFT=0이면 사용할 수 없다
         */
    KW_TRIG_WORK,               /**<
         * \~english @brief kw_work_submit() to the queue of the trigger, in the ISR stage
         * \~korean  @brief ISR 단계에서 트리거 큐에 kw_work_submit() 호출
         */
    KW_TRIG_NOTIFY,             /**<
         * \~english @brief kw_thread_notify(), in the ISR stage
         * \~korean  @brief ISR 단계에서 kw_thread_notify() 호출
         */
    KW_TRIG_SEM                 /**<
         * \~english @brief kw_sem_give(), in the ISR stage
         * \~korean  @brief ISR 단계에서 kw_sem_give() 호출
         */
};

/**
 * \~english @brief Flags of a job (kw_trig_ent_t.flags); an entry of a standing list has none.
 * \~korean  @brief 작업 플래그다(kw_trig_ent_t.flags).
 *           상시 목록의 항목에는 플래그가 없다.
 */
#define KW_TRIG_F_FIRST    0x01u        /**<
     * \~english @brief before the standing list; several of them in the order in which they were posted
     * \~korean  @brief 상시 목록보다 먼저 실행한다.
     *           여러 개면 등록 순서대로 실행한다.
     */
#define KW_TRIG_F_RUN_LATE 0x02u        /**<
     * \~english @brief SOFT: runs also when it is one frame late, with c->late == 1.
     *           Else it is dropped and reported
     * \~korean  @brief SOFT 작업이 한 프레임 늦어도 c->late == 1로 실행한다.
     *           이 플래그가 없으면 버리고 보고한다.
     */
#define KW_TRIG_F_GROUP(n) ((n) << 4)   /**<
     * \~english @brief group 1..15 of the job: it runs only while bit n of `groups` of the standing list is set.
     *           0: always. While it is off a repeated job moves on by its period without a run and without a report, and `count`
     *           stays; a job for one frame is gone. Frames that are lost to a SOFT job (`missed`) follow the same rule
     * \~korean  @brief 작업 그룹은 1..15다.
     *           상시 목록의 `groups`에서 비트 n이 켜진 동안에만 실행한다. 0이면 항상 실행한다. 그룹이 꺼져 있으면 반복 작업은
     *           실행이나 보고 없이 주기만큼 뒤로 가며 `count`는 그대로다. 일회성 작업은 사라진다. SOFT 작업이 놓친
     *           프레임(`missed`)에도 같은 규칙을 적용한다.
     */

/**
 * \~english @brief One thing to do.
 *           In a standing list it may be const data in flash. The layout is part of the module ABI.
 * \~korean  @brief 실행할 항목 하나다.
 *           상시 목록에서는 플래시에 상수로 둘 수 있다. 메모리 배치는 모듈 ABI에 포함된다.
 */
typedef struct kw_trig_ent {
    void (*fn)(const struct kw_trig_ctx *c, void *arg);     /**<
         * \~english @brief ISR, SOFT: must not block.
         *           Other modes: not used
         * \~korean  @brief ISR과 SOFT에서는 대기하면 안 된다.
         *           다른 모드에서는 사용하지 않는다.
         */
    void *arg;                  /**<
         * \~english @brief ISR, SOFT: for fn.
         *           WORK: kw_work_t *, NOTIFY: kw_thread_t *, SEM: kw_sem_t *
         * \~korean  @brief ISR과 SOFT에서는 fn에 넘긴다.
         *           WORK는 kw_work_t *, NOTIFY는 kw_thread_t *, SEM은 kw_sem_t *다.
         */
    uint32_t bits;              /**<
         * \~english @brief NOTIFY: the bits; bit 31 belongs to the drivers
         * \~korean  @brief NOTIFY의 알림 비트다.
         *           비트 31은 드라이버용이다.
         */
    uint8_t mode, flags;        /**<
         * \~english @brief KW_TRIG_ISR...; KW_TRIG_F_...
         * \~korean  @brief 모드 KW_TRIG_ISR...와 플래그 KW_TRIG_F_...
         */
    uint16_t rsv;               /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
} kw_trig_ent_t;

/**
 * \~english @brief What a function of an entry is told.
 *           Lives on the stack of the stage: valid during the call. Part of the module ABI.
 * \~korean  @brief 항목 함수에 전달하는 정보다.
 *           단계의 스택에 있으므로 호출 중에만 유효하다. 모듈 ABI에 포함된다.
 */
typedef struct kw_trig_ctx {
    kw_trig_t *trig;
    uint32_t frame;             /**<
         * \~english @brief the frame that this belongs to
         * \~korean  @brief 이 작업이 속한 프레임
         */
    uint32_t late;              /**<
         * \~english @brief frames that had started since then when this was called: 0 is normal
         * \~korean  @brief 호출 시점까지 그 뒤에 시작한 프레임 수다.
         *           정상이면 0이다.
         */
    uint32_t t0;                /* kw_arch_cycles_local() at the entry of the last kw_trig_fire(); 0 if the port has none */
    kw_trig_job_t *job;         /**<
         * \~english @brief NULL for an entry of the standing list
         * \~korean  @brief 상시 목록의 항목이면 NULL
         */
    const kw_trig_ent_t *ent;   /**<
         * \~english @brief the entry; NULL if a report is about none
         * \~korean  @brief 해당 항목이다.
         *           특정 항목과 무관한 보고라면 NULL이다.
         */
} kw_trig_ctx_t;

/**
 * \~english @brief A standing list: what runs in every frame while this list is the current one, in the order of the array.
 *           The kernel does not check it: the first n_hard entries must have a mode of the ISR stage, the n_soft behind them the
 *           mode SOFT, and no NOTIFY bit 31. Put the wake-ups behind the functions that write what the woken threads read. With
 *           KW_CFG_TRIG_SOFT=0 n_soft must be 0. Part of the module ABI.
 * \~korean  @brief 상시 목록이다.
 *           현재 목록으로 쓰이는 동안 매 프레임마다 배열 순서대로 실행한다. 커널은 검사하지 않으므로 앞 n_hard개는 ISR 단계
 *           모드로, 그 뒤 n_soft개는 SOFT 모드로 지정한다. NOTIFY의 비트 31은 사용하면 안 된다. 깨어날 스레드가 읽을 내용을 쓰는
 *           함수를 먼저 두고 그 뒤에 깨우는 항목을 둔다. KW_CFG_TRIG_SOFT=0이면 n_soft는 0이어야 한다. 모듈 ABI에 포함된다.
 */
typedef struct kw_trig_set {
    const kw_trig_ent_t *ent;
    uint8_t n_hard, n_soft;
    uint16_t groups;            /**<
         * \~english @brief bit n: jobs of KW_TRIG_F_GROUP(n) run
         * \~korean  @brief 비트 n을 켜면 KW_TRIG_F_GROUP(n) 작업 실행
         */
} kw_trig_set_t;

/**
 * \~english @brief A job.
 *           The memory is the caller's, from kw_trig_post() until it is idle again. Only the kernel writes the fields after
 *           kw_trig_job_init(). The layout does not depend on options: it is part of the module ABI.
 * \~korean  @brief 작업 하나다.
 *           kw_trig_post()부터 다시 유휴 상태가 될 때까지 호출자가 메모리를 소유한다. kw_trig_job_init() 뒤에는 커널만 필드에
 *           쓴다. 메모리 배치는 옵션과 무관하며 모듈 ABI에 포함된다.
 */
struct kw_trig_job {
    kw_trig_job_t *next, *prev;
    kw_trig_ent_t e;
    kw_trig_t *trig;
    uint32_t due;               /**<
         * \~english @brief frame in which it runs
         * \~korean  @brief 실행할 프레임
         */
    uint16_t period, count;     /**<
         * \~english @brief period 0: once, k: every k frames; count: runs that are left, 0: until it is cancelled.
         *           It is 1 in the last run and stays so
         * \~korean  @brief period가 0이면 한 번, k이면 k프레임마다 실행한다.
         *           count는 남은 실행 횟수로 0이면 취소할 때까지 실행한다. 마지막 실행 때는 1이며 이후에도 1로 남는다.
         */
    uint8_t state, rsv;
    uint16_t missed;            /**<
         * \~english @brief runs that did not take place: dropped, or their frame had started before the run in front of them
         *           ended.
         *           They use up `count` like others: a repeated job never lags behind its period. Frames in which the group of
         *           the job is off are no runs: they are not counted and take nothing from `count`. For frames that are lost
         *           together, the list of the last frame that has started says whether it is off
         * \~korean  @brief 버려졌거나 앞선 실행이 끝나기 전에 해당 프레임이 시작되어 실행하지 못한 횟수다.
         *           이때도 `count`를 소비하므로 반복 작업은 주기보다 뒤처지지 않는다. 그룹이 꺼진 프레임은 실행 횟수에 포함하지
         *           않고 `count`도 줄이지 않는다. 여러 프레임을 한꺼번에 놓치면 마지막으로 시작한 프레임의 목록을 기준으로 그룹이
         *           꺼졌는지 결정한다.
         */
};

/**
 * \~english @brief Reasons of kw_trig_cfg_t.on_miss.
 * \~korean  @brief kw_trig_cfg_t.on_miss가 호출되는 이유다.
 */
enum {
    KW_TRIG_MISS_DROP = 1,      /**<
         * \~english @brief SOFT work was not started before the next frame and is dropped
         * \~korean  @brief 다음 프레임 전에 시작하지 못한 SOFT 작업을 버림
         */
    KW_TRIG_MISS_LATE,          /**<
         * \~english @brief the same, but it has KW_TRIG_F_RUN_LATE, is one frame late and runs now
         * \~korean  @brief 같은 상황에서 KW_TRIG_F_RUN_LATE가 있어 한 프레임 늦은 지금 실행함
         */
    KW_TRIG_MISS_OVERRUN,       /**<
         * \~english @brief a frame started before the soft stage of the one before had ended: c->frame, no entry
         * \~korean  @brief 이전 프레임의 소프트 단계가 끝나기 전에 새 프레임이 시작됨.
         *           c->frame만 있고 항목은 없다.
         */
    KW_TRIG_MISS_SET,           /**<
         * \~english @brief the SOFT entries of the standing list are dropped for this frame, all of them: no entry
         * \~korean  @brief 이 프레임에서 상시 목록의 모든 SOFT 항목을 버림.
         *           특정 항목은 없다.
         */
    KW_TRIG_MISS_DEADLINE,      /**<
         * \~english @brief SOFT work was not started within soft_deadline, with c->late == 0.
         *           It is dropped, or runs now if it has KW_TRIG_F_RUN_LATE
         * \~korean  @brief c->late == 0이지만 soft_deadline 안에 SOFT 작업을 시작하지 못했다.
         *           버리거나 KW_TRIG_F_RUN_LATE가 있으면 지금 실행한다.
         */
    KW_TRIG_MISS_BUDGET,        /**<
         * \~english @brief the ISR stage took longer than isr_budget
         * \~korean  @brief ISR 단계가 isr_budget보다 오래 걸림
         */
    KW_TRIG_MISS_WORK,          /**<
         * \~english @brief the work item was still waiting in its queue from before, or the trigger has no queue
         * \~korean  @brief 앞서 등록한 작업 항목이 아직 큐에서 기다리거나 트리거에 큐가 없음
         */
    KW_TRIG_MISS_WAKE,          /**<
         * \~english @brief the wake-up failed: the semaphore was at its maximum, or the entry names no thread.
         *           Bits that the thread has not taken yet are no failure and are not reported, they stay set: the thread
         *           compares kw_trig_frame(), or the entry uses a semaphore with a maximum of 1
         * \~korean  @brief 세마포어가 최댓값이거나 항목이 스레드를 지정하지 않아 깨우지 못했다.
         *           스레드가 아직 가져가지 않은 비트는 실패로 보고하지 않고 설정된 채로 둔다. 스레드에서 kw_trig_frame()을
         *           비교하거나 항목에서 최댓값이 1인 세마포어를 쓴다.
         */
    KW_TRIG_MISS_REFIRE         /**<
         * \~english @brief kw_trig_fire() came before the ISR stage had ended, and did nothing
         * \~korean  @brief ISR 단계가 끝나기 전에 kw_trig_fire()가 호출되어 아무 일도 하지 않음
         */
};

/**
 * \~english @brief Flags of kw_trig_cfg_t.flags: what loadable modules must not do with this trigger (KW_EPERM).
 *           A job is taken for one of a module if its function, or the job itself, lies in the block that the loader has made for
 *           the module, .bss included: not the memory of kw_malloc(). Only looked at when the job is posted; standing lists are
 *           not.
 * \~korean  @brief kw_trig_cfg_t.flags는 동적 모듈이 이 트리거에서 할 수 없는 동작(KW_EPERM)을 정한다.
 *           작업 함수 또는 작업 자체가 로더가 모듈용으로 만든 블록(.bss 포함)에 있으면 모듈 작업으로 본다. kw_malloc()으로 얻은
 *           메모리는 제외한다. 작업을 등록할 때만 검사하며 상시 목록은 검사하지 않는다.
 */
#define KW_TRIG_MOD_NO_ISR    0x01u     /**<
     * \~english @brief post jobs of mode ISR
     * \~korean  @brief ISR 모드 작업 등록
     */
#define KW_TRIG_MOD_NO_ATTACH 0x02u     /**<
     * \~english @brief repeat without an end: period != 0 and count == 0
     * \~korean  @brief period != 0이고 count == 0인 무한 반복
     */

/**
 * \~english @brief The constant part of a trigger.
 *           Must stay as long as the trigger: it keeps the pointer only.
 * \~korean  @brief 트리거의 상수 부분이다.
 *           트리거는 포인터만 보관하므로 트리거가 있는 동안 계속 유지해야 한다.
 */
typedef struct kw_trig_cfg {
    const char *name;           /**<
         * \~english @brief for kw_trig_find(), different for each trigger.
         *           NULL: cannot be found
         * \~korean  @brief kw_trig_find()에 쓸 이름으로 트리거마다 달라야 한다.
         *           NULL이면 찾을 수 없다.
         */
    kw_workq_t *wq;             /**<
         * \~english @brief queue for the mode WORK.
         *           NULL: no such work
         * \~korean  @brief WORK 모드용 큐다.
         *           NULL이면 이 모드의 작업이 없다.
         */
    void (*on_miss)(const kw_trig_ctx_t *c, int reason);    /**<
         * \~english @brief reports KW_TRIG_MISS_..., in the stage in which it is noticed: interrupt context, no lock held, must
         *           not block.
         *           May be NULL
         * \~korean  @brief KW_TRIG_MISS_...를 감지한 단계에서 보고한다.
         *           인터럽트 문맥이며 잠금을 잡지 않고 대기하면 안 된다. NULL이어도 된다.
         */
    uint32_t isr_budget;        /**<
         * \~english @brief cycles of kw_arch_cycles_local() that the ISR stage may take.
         *           0: not checked. Nor is it, or the next one, on a port without a cycle counter
         * \~korean  @brief ISR 단계에 허용되는 kw_arch_cycles_local() 사이클 수다.
         *           0이면 검사하지 않는다. 사이클 카운터가 없는 포트에서는 이 값과 다음 값을 모두 검사하지 않는다.
         */
    uint32_t soft_deadline;     /**<
         * \~english @brief cycles after kw_trig_fire() at which SOFT work must have started.
         *           0: not checked
         * \~korean  @brief kw_trig_fire() 뒤 SOFT 작업이 시작되어야 하는 기한을 사이클로 나타낸다.
         *           0이면 검사하지 않는다.
         */
    uint8_t max_hard, max_soft; /**<
         * \~english @brief jobs that may be due in one frame: for the ISR stage, for the soft stage
         * \~korean  @brief 한 프레임에 실행할 수 있는 작업 수로 각각 ISR 단계와 소프트 단계의 한도다.
         */
    uint8_t max_jobs;           /**<
         * \~english @brief jobs that may be posted at a time, 1..255: a post walks past that many with interrupts masked.
         *           64 is a good value
         * \~korean  @brief 동시에 등록할 수 있는 작업 수는 1..255다.
         *           등록할 때 인터럽트를 막고 이 수만큼 순회한다. 64가 적당하다.
         */
    uint8_t flags;              /**<
         * \~english @brief KW_TRIG_MOD_...
         * \~korean  @brief KW_TRIG_MOD_...
         *           플래그
         */
} kw_trig_cfg_t;

/**
 * \~english @brief Counters of a trigger, written with KW_CFG_TRIG_STATS=1.
 *           The numbers of 16 bits wrap. Cycles: 0 on a port without a cycle counter; they include the interrupts that came in
 *           between. `fn_max` and `fn` are written together under the lock of the trigger: who reads them without it may see the
 *           time of one function with the address of another.
 * \~korean  @brief KW_CFG_TRIG_STATS=1일 때 기록하는 트리거 카운터다.
 *           16비트 값은 범위를 넘으면 순환한다. 사이클 수에는 중간에 들어온 인터럽트가 포함되며 사이클 카운터가 없는 포트에서는
 *           0이다. `fn_max`와 `fn`은 트리거 잠금을 잡고 함께 기록하므로 잠금 없이 읽으면 한 함수의 시간과 다른 함수의 주소를 볼
 *           수 있다.
 */
typedef struct kw_trig_stats {
    uint32_t isr_max;           /**<
         * \~english @brief longest ISR stage, cycles from the entry of kw_trig_fire()
         * \~korean  @brief 가장 오래 걸린 ISR 단계의 사이클 수다.
         *           kw_trig_fire() 진입부터 잰다.
         */
    uint32_t soft_end_max;      /**<
         * \~english @brief latest end of a turn of the soft stage, cycles from the entry of the last kw_trig_fire() before the
         *           turn
         * \~korean  @brief 소프트 단계 종료까지 걸린 최대 사이클 수다.
         *           해당 단계 직전의 마지막 kw_trig_fire() 진입부터 잰다.
         */
    uint32_t fn_max;            /**<
         * \~english @brief longest function, cycles
         * \~korean  @brief 가장 오래 걸린 함수의 사이클 수
         */
    const void *fn;             /**<
         * \~english @brief that function
         * \~korean  @brief 해당 함수
         */
    uint16_t overrun;           /**<
         * \~english @brief KW_TRIG_MISS_OVERRUN
         * \~korean  @brief KW_TRIG_MISS_OVERRUN 횟수
         */
    uint16_t late_post;         /**<
         * \~english @brief calls that returned KW_ELATE
         * \~korean  @brief KW_ELATE를 반환한 호출 수
         */
    uint16_t dropped;           /**<
         * \~english @brief SOFT work that was dropped, each entry of a list
         * \~korean  @brief 버린 SOFT 작업 수다.
         *           목록은 항목별로 센다.
         */
    uint16_t refire;            /**<
         * \~english @brief KW_TRIG_MISS_REFIRE
         * \~korean  @brief KW_TRIG_MISS_REFIRE 횟수
         */
} kw_trig_stats_t;

/**
 * \~english @brief A trigger.
 *           The layout is here only because a static variable needs a size, which no option changes. Read `stats`; the other
 *           fields are the kernel's.
 * \~korean  @brief 트리거다.
 *           정적 변수에 크기가 필요해서 여기에 메모리 배치를 명시하며 어떤 옵션으로도 크기는 변하지 않는다. `stats`만 읽는다.
 *           다른 필드는 커널 전용이다.
 */
struct kw_trig {
    kw_spinlock_t lock;
    uint32_t seq;                       /**<
         * \~english @brief last frame that has started
         * \~korean  @brief 마지막으로 시작한 프레임
         */
    uint32_t done;                      /**<
         * \~english @brief last frame whose stages have ended
         * \~korean  @brief 모든 단계가 끝난 마지막 프레임
         */
    uint32_t t0;                        /**<
         * \~english @brief cycle counter at the entry of the last fire
         * \~korean  @brief 마지막 트리거 발생 함수 진입 시점의 사이클 카운터
         */
    const kw_trig_cfg_t *cfg;
    kw_trig_t *reg_next;                /**<
         * \~english @brief list of all triggers
         * \~korean  @brief 모든 트리거의 목록
         */
    kw_trig_t *soft_next;               /**<
         * \~english @brief triggers that wait for the soft stage
         * \~korean  @brief 소프트 단계를 기다리는 트리거
         */
    kw_trig_job_t *head, *tail;         /**<
         * \~english @brief posted jobs by frame
         * \~korean  @brief 프레임별 등록 작업
         */
    kw_trig_job_t *hint[2];             /**<
         * \~english @brief of the next frame: the last job without, the last with KW_TRIG_F_FIRST; NULL: not known, or none
         * \~korean  @brief 다음 프레임에서 KW_TRIG_F_FIRST가 없는 마지막 작업과 있는 마지막 작업이다.
         *           모르거나 없으면 NULL이다.
         */
    kw_trig_job_t *run[2], *soft[2];    /**<
         * \~english @brief first and last job taken out for the ISR stage and for the soft stage
         * \~korean  @brief ISR 단계와 소프트 단계에 쓸 작업 중 꺼낸 첫 작업과 마지막 작업
         */
    kw_trig_job_t *busy[2];             /**<
         * \~english @brief the job whose turn it is in the ISR stage and in the soft stage; NULL: none.
         *           KW_CFG_MODULES=1 only, and so is the NULL in soft_set[0]
         * \~korean  @brief ISR 단계와 소프트 단계에서 현재 차례인 작업이다.
         *           없으면 NULL이다. soft_set[0]의 NULL과 마찬가지로 KW_CFG_MODULES=1일 때만 사용한다.
         */
    const kw_trig_set_t *set;           /**<
         * \~english @brief the standing list; NULL: empty
         * \~korean  @brief 상시 목록이다.
         *           NULL이면 비어 있다.
         */
    const kw_trig_set_t *next_set;      /**<
         * \~english @brief replaces it from frame next_from on, if has_next
         * \~korean  @brief has_next이면 프레임 next_from부터 이 목록으로 교체한다
         */
    uint32_t next_from;
    struct {
        const kw_trig_set_t *set;
        uint32_t frame;
    } soft_set[2];                      /**<
         * \~english @brief lists with SOFT entries: the one in work, or NULL, with the frame of what the soft stage does now; and
         *           the latest one, NULL when it is in work or done
         * \~korean  @brief SOFT 항목이 있는 목록 두 개다.
         *           첫째는 현재 소프트 단계가 처리하는 프레임과 작업 중인 목록(없으면 NULL)이고 둘째는 최신 목록(작업 중이거나
         *           끝났으면 NULL)이다.
         */
    uint8_t n_jobs;                     /**<
         * \~english @brief posted jobs
         * \~korean  @brief 등록된 작업 수
         */
    uint8_t n_rep_hard, n_rep_soft;     /**<
         * \~english @brief repeated ones among them
         * \~korean  @brief 그중 반복 작업 수
         */
    uint8_t stage;                      /**<
         * \~english @brief what runs now
         * \~korean  @brief 현재 실행 중인 단계
         */
    uint8_t has_next;
    uint8_t closed;                     /**<
         * \~english @brief reserved, 0
         * \~korean  @brief 예약 필드로 0
         */
    uint8_t rsv[2];
    kw_evt_t evt;                       /**<
         * \~english @brief threads that wait for the end of a frame or of a job: only its queue is used
         * \~korean  @brief 프레임이나 작업의 종료를 기다리는 스레드용이다.
         *           큐만 사용한다.
         */
    kw_trig_stats_t stats;
};

/* ---- the trigger -------------------------------------------------------
 * 트리거 */
/**
 * \~english @brief Set up *t, whose content may be anything, and register it.
 *           The first frame will be number 1; until then kw_trig_frame() and kw_trig_done() are 0. The standing list is empty.
 *             t     the trigger; its memory stays until kw_trig_destroy()
 *           cfg   its constant part KW_OK; KW_EINVAL: a NULL, max_jobs is 0, *t is registered already, or the interrupt line of
 *                 the soft stage cannot be switched on, which the first call does (KW_CFG_TRIG_SOFT=1; its priority does not fit,
 *                 see kw_arch_irq_enable()). Boot, but with KW_CFG_TRIG_SOFT=1 only if KW_CFG_IRQ_CORE is 0; thread, with
 *                 interrupts on.
 * \~korean  @brief 기존 내용과 관계없이 *t를 초기화해 등록한다.
 *           첫 프레임 번호는 1이며 그전에는 kw_trig_frame()과 kw_trig_done()이 0이다. 상시 목록은 비어 있다. t는 트리거로
 *           kw_trig_destroy()까지 메모리를 유지한다. cfg는 상수 부분이다. 성공하면 KW_OK를 반환한다. NULL을 넘겼거나 max_jobs가
 *           0이거나 *t가 이미 등록됐거나 소프트 단계의 인터럽트 라인을 켤 수 없으면 KW_EINVAL을 반환한다. 라인은 첫 호출에서 켜며
 *           KW_CFG_TRIG_SOFT=1에서 우선순위가 맞지 않으면 실패한다(kw_arch_irq_enable() 참고). 부팅 중에는 KW_CFG_TRIG_SOFT=1이면
 *           KW_CFG_IRQ_CORE가 0일 때만 호출할 수 있다. 스레드에서는 인터럽트를 켜고 호출한다.
 */
int kw_trig_init(kw_trig_t *t, const kw_trig_cfg_t *cfg);

/**
 * \~english @brief Take *t out of the register.
 *           The caller has switched its source off first and waited for the handler (kw_arch_irq_disable(), kw_arch_irq_sync()).
 *           No call that is given the trigger may be under way or come later, in any context: one that has not taken a lock yet
 *           cannot be seen, and would use memory that is free. kw_trig_cancel() and kw_trig_job_wait() are given a job only and
 *           may run at the same time. KW_OK: the memory and the standing list are free; KW_EBUSY: a job is still posted, a stage
 *           has not ended, or a thread is still in kw_trig_wait() or kw_trig_job_wait() on it, also one that was woken or has
 *           timed out and has not run since: nothing has changed, call again later, which for a caller more urgent than that
 *           thread means after a sleep; KW_EINVAL: *t is not registered. Thread.
 * \~korean  @brief *t의 등록을 해제한다.
 *           호출자는 먼저 발생원을 끄고 핸들러가 끝나기를 기다려야 한다(kw_arch_irq_disable(), kw_arch_irq_sync()). 어느
 *           환경에서도 이 트리거를 인자로 받는 호출이 진행 중이거나 나중에 들어와서는 안 된다. 아직 잠금을 잡지 않은 호출은
 *           감지할 수 없어 해제된 메모리를 쓸 수 있다. kw_trig_cancel()과 kw_trig_job_wait()는 작업만 받으므로 동시에 실행해도
 *           된다. KW_OK이면 메모리와 상시 목록을 해제할 수 있다. 작업이 여전히 등록돼 있거나 단계가 끝나지 않았거나 이 트리거의
 *           kw_trig_wait()나 kw_trig_job_wait()에 스레드가 남아 있으면 KW_EBUSY다. 깨어나거나 시간이 끝난 뒤 아직 실행되지 않은
 *           스레드도 포함한다. 이때는 바뀐 것이 없으므로 나중에 다시 호출한다. 호출자의 우선순위가 그 스레드보다 높으면 잠시 잔
 *           뒤 호출한다. *t가 등록되지 않았으면 KW_EINVAL이다. 스레드에서 호출한다.
 */
int kw_trig_destroy(kw_trig_t *t);

/**
 * \~english @brief The registered trigger with this name, or NULL.
 *           The pointer is good until its owner destroys the trigger: find it again after the module that owns it was unloaded.
 *           Thread.
 * \~korean  @brief 이 이름으로 등록된 트리거 또는 NULL을 반환한다.
 *           소유자가 트리거를 없앨 때까지 포인터가 유효하다. 소유 모듈이 언로드된 뒤에는 다시 찾는다. 스레드에서 호출한다.
 */
kw_trig_t *kw_trig_find(const char *name);

/**
 * \~english @brief Start the next frame and run its ISR stage; returns when that has ended.
 *           This call is the deadline of the frame: what asks for the frame later is too late (KW_ELATE). To be called from one
 *           source only: a call before the ISR stage of the one before has ended starts no frame, it is reported as
 *           KW_TRIG_MISS_REFIRE. Call from the source interrupt on its assigned core or from a thread inside kw_irq_lock().
 *           A trigger with SOFT work requires the interrupt or thread to run on KW_CFG_IRQ_CORE. An ISR-only trigger may
 *           run on a different core selected by the board's IRQ affinity. No other lock may be held.
 * \~korean  @brief 다음 프레임을 시작해 ISR 단계를 실행하고 이 단계가 끝나면 반환한다.
 *           이 호출이 프레임 요청의 마감 시점이므로 뒤늦게 요청하면 KW_ELATE다. 발생원 하나에서만 호출해야 한다. 이전 ISR 단계가
 *           끝나기 전에 호출하면 프레임을 시작하지 않고 KW_TRIG_MISS_REFIRE로 보고한다. 발생원 인터럽트에 배정된 코어에서
 *           또는 kw_irq_lock()을 호출한 스레드에서 실행한다. SOFT 작업이 있으면 인터럽트나 스레드를 KW_CFG_IRQ_CORE에
 *           고정한다. ISR만 쓰는 트리거는 보드가 IRQ를 배정한 다른 코어에서도 실행할 수 있다. 다른 잠금을 잡고 있으면 안 된다.
 */
void kw_trig_fire(kw_trig_t *t);

/**
 * \~english @brief The soft stage.
 *           The handler of the line trig_soft, KW_DT_TRIG_SOFT_IRQ, calls it: kw_irq_dispatch() of the driver core does. Only a
 *           firmware without the driver model (KW_CFG_DRIVER_MODEL=0), which has a kw_irq_dispatch() of its own, calls it itself.
 *           Only with KW_CFG_TRIG_SOFT=1. Interrupt, on core KW_CFG_IRQ_CORE.
 * \~korean  @brief 소프트 단계다.
 *           trig_soft 라인(KW_DT_TRIG_SOFT_IRQ)의 핸들러인 드라이버 코어의 kw_irq_dispatch()가 호출한다. 드라이버 모델이
 *           없어(KW_CFG_DRIVER_MODEL=0) 자체 kw_irq_dispatch()가 있는 펌웨어만 직접 호출한다. KW_CFG_TRIG_SOFT=1일 때만 사용한다.
 *           코어 KW_CFG_IRQ_CORE의 인터럽트에서 호출한다.
 */
void kw_trig_soft_run(void);

/**
 * \~english @brief Number of the last frame that has started.
 *           One word is read, without a lock. Any context.
 * \~korean  @brief 마지막으로 시작한 프레임 번호다.
 *           잠금 없이 한 워드만 읽는다. 모든 환경에서 호출할 수 있다.
 */
uint32_t kw_trig_frame(const kw_trig_t *t);

/**
 * \~english @brief Number of the last frame whose ISR stage and soft stage have both ended; so have those of all frames before
 *           it.
 *           What they wrote is visible to the caller. One word is read, without a lock. Any context.
 * \~korean  @brief ISR 단계와 소프트 단계가 모두 끝난 마지막 프레임 번호다.
 *           그 이전 프레임의 단계도 모두 끝났으며 그동안 쓴 내용이 호출자에게 보인다. 잠금 없이 한 워드만 읽는다. 모든 환경에서
 *           호출할 수 있다.
 */
uint32_t kw_trig_done(const kw_trig_t *t);

/**
 * \~english @brief Wait until kw_trig_done() has reached `frame`.
 *           timeout   ticks, KW_NO_WAIT or KW_FOREVER KW_OK: it has, now or before the call. Else KW_ETIMEOUT; KW_EAGAIN with
 *                     KW_NO_WAIT; KW_EISR where blocking is not allowed, functions of a stage included. Thread.
 * \~korean  @brief kw_trig_done()이 `frame`에 도달할 때까지 기다린다.
 *           timeout은 tick 수, KW_NO_WAIT 또는 KW_FOREVER다. 이미 도달했거나 기다리던 중 도달하면 KW_OK다. 그 밖에는 KW_ETIMEOUT,
 *           KW_NO_WAIT이면 KW_EAGAIN, 단계 안의 함수를 포함해 대기가 허용되지 않는 환경이면 KW_EISR을 반환한다. 스레드에서
 *           호출한다.
 */
int kw_trig_wait(kw_trig_t *t, uint32_t frame, uint32_t timeout);

/**
 * \~english @brief Replace the standing list from the next frame on.
 *           No frame runs parts of two lists.
 *             set    the new list, which must stay with its entries until it is replaced and released. NULL: an empty list
 *           from   gets the first frame that uses the new list. May be NULL 0: the old list is not in use any more, its memory is
 *                  free now. 1: frame *from - 1 still runs with the old list, which is free when kw_trig_done() has reached that
 *                  frame. No later call changes that: until then kw_trig_txn_commit() refuses a list for a frame after *from. The
 *                  new list is in force from the moment no frame runs: at once with 0, with 1 when frame *from - 1 has ended.
 *                  From then on only another list for frame *from takes its place; one that kw_trig_txn_commit() brings for a
 *                  later frame comes behind it. Only one replacement can wait, those of kw_trig_txn_commit() included: a second
 *                  call before the first has taken place takes it back. The list of the first was then never used and is free at
 *                  once; the return value is about the list that the running frame uses. Posted jobs stay as they are. Any
 *                  context, functions of a stage included: they always get 1.
 * \~korean  @brief 다음 프레임부터 상시 목록을 바꾼다.
 *           한 프레임에서 두 목록의 일부를 섞어 실행하지 않는다. set은 새 목록으로 교체되어 사용이 끝날 때까지 항목과 함께
 *           유지해야 한다. NULL은 빈 목록을 뜻한다. from은 새 목록을 처음 쓰는 프레임을 받으며 NULL이어도 된다. 0을 반환하면 이전
 *           목록을 더 이상 쓰지 않으므로 즉시 메모리를 해제할 수 있다. 1이면 *from - 1 프레임이 이전 목록으로 실행 중이므로
 *           kw_trig_done()이 그 프레임에 도달하면 해제할 수 있다. 이후 호출로도 이 조건은 바뀌지 않는다. 그때까지
 *           kw_trig_txn_commit()은 *from 뒤의 프레임에 대한 목록을 거부한다. 실행 중인 프레임이 없어지는 순간 새 목록이 적용된다.
 *           반환값이 0이면 즉시, 1이면 *from - 1 프레임이 끝날 때다. 이후에는 *from 프레임에 대한 다른 목록만 이를 대체한다.
 *           kw_trig_txn_commit()이 더 뒤의 프레임에 넣는 목록은 그다음에 적용된다. kw_trig_txn_commit()을 포함해 교체 요청은
 *           하나만 대기할 수 있으므로 첫 교체가 적용되기 전에 두 번째 호출이 오면 첫 요청이 취소된다. 이때 첫 목록은 한 번도 쓰지
 *           않았으므로 곧바로 해제할 수 있다. 반환값은 실행 중인 프레임이 사용하는 목록에 관한 것이다. 등록된 작업은 그대로다.
 *           단계 안의 함수를 포함한 모든 환경에서 호출할 수 있다. 단계 안에서 호출하면 항상 1을 받는다.
 */
int kw_trig_set_swap(kw_trig_t *t, const kw_trig_set_t *set, uint32_t *from);

/* ---- jobs --------------------------------------------------------------
 * 작업 */
/**
 * \~english @brief Prepare a job.
 *           It must not be posted, and its function must not run: the kernel's fields are written, too. Memory that was never
 *           prepared must not be given to the other functions.
 *             e        what it does; copied
 *             period   0: once; k: every k frames, at most KW_CFG_TRIG_HORIZON
 *           count    with a period: number of runs, 0: until it is cancelled. Else not used. After the last run it has to be
 *                    prepared again to get another number: posted as it is, it runs once Any context.
 * \~korean  @brief 작업을 준비한다.
 *           커널 필드도 쓰므로 작업이 등록된 상태이거나 함수가 실행 중이면 안 된다. 한 번도 준비하지 않은 메모리를 다른 함수에
 *           넘기면 안 된다. e는 실행할 내용으로 복사한다. period는 0이면 한 번, k이면 k프레임마다 실행하며 최댓값은
 *           KW_CFG_TRIG_HORIZON이다. 주기가 있으면 count는 실행 횟수고 0이면 취소할 때까지 반복한다. 그 외에는 쓰지 않는다.
 *           마지막 실행 후 다른 횟수를 지정하려면 다시 준비해야 한다. 그대로 등록하면 한 번 실행한다. 모든 환경에서 호출할 수
 *           있다.
 */
void kw_trig_job_init(kw_trig_job_t *j, const kw_trig_ent_t *e, uint16_t period, uint16_t count);

/**
 * \~english @brief Post a job for a frame.
 *           A job never runs in another frame than the one that the caller is told. Jobs of one frame run in the order in which
 *           they came into the line; a repeated job comes into it again after each run. While the function of a job runs, the job
 *           may be posted again, by itself or by others: that takes the place of its next repetition, and the period goes on from
 *           the new frame. If this fails, the repetition stays as it was. A frame has room for max_hard jobs of the ISR stage and
 *           max_soft of the soft stage. A repeated job takes one of them in every frame, whatever its period.
 *             frame   absolute number, at most KW_CFG_TRIG_HORIZON after kw_trig_frame()
 *           got     gets the frame of the first run. May be NULL A SOFT job may also be posted for the frame that has just
 *                   started, as long as its ISR stage runs: an ISR function can say what the soft stage of its own frame has to
 *                   do. KW_OK. Else nothing is posted: KW_ELATE: the frame has started already (SOFT: its ISR stage has ended);
 *                   KW_ENOSPC: more than max_hard, max_soft or max_jobs; KW_EINVAL: the frame or the period is beyond
 *                   KW_CFG_TRIG_HORIZON, NOTIFY bit 31, an unknown mode; KW_EBUSY: the job is posted already, or it was cancelled
 *                   and its function has not returned yet; KW_EPERM: the trigger refuses this to modules; KW_ENOTSUP: SOFT with
 *                   KW_CFG_TRIG_SOFT=0, WORK for a trigger without a queue. Interrupts are masked while the posted jobs are
 *                   searched. A job for a frame behind those of all others is put there at once, a repeated job looks at each of
 *                   them, any other at max_jobs at the most. A job may not be posted to two triggers at the same moment. Any
 *                   context.
 * \~korean  @brief 지정한 프레임에 작업을 등록한다.
 *           호출자에게 알린 프레임 외에는 실행하지 않는다. 한 프레임의 작업은 대기열에 들어온 순서로 실행하며 반복 작업은 실행할
 *           때마다 다시 줄을 선다. 작업 함수 실행 중에는 함수 자신이나 다른 코드가 다시 등록할 수 있다. 이때 다음 반복을 새
 *           등록으로 대체하고 새 프레임부터 주기를 이어 간다. 실패하면 기존 반복은 그대로다. 한 프레임에 ISR 단계 작업은
 *           max_hard개, 소프트 단계 작업은 max_soft개까지 들어간다. 반복 작업은 주기와 관계없이 매 프레임에서 자리 하나를
 *           차지한다. frame은 절대 번호이며 kw_trig_frame()에서 최대 KW_CFG_TRIG_HORIZON 뒤까지다. got은 첫 실행 프레임을 받으며
 *           NULL이어도 된다. SOFT 작업은 방금 시작한 프레임도 ISR 단계가 진행 중이면 등록할 수 있다. 따라서 ISR 함수에서 같은
 *           프레임의 소프트 단계가 할 일을 지정할 수 있다. 성공하면 KW_OK다. 다음 오류이면 아무것도 등록하지 않는다. KW_ELATE는
 *           프레임이 이미 시작된 경우다(SOFT는 ISR 단계가 끝난 경우). KW_ENOSPC는 max_hard, max_soft, max_jobs 중 하나를 넘은
 *           경우다. KW_EINVAL은 프레임이나 주기가 KW_CFG_TRIG_HORIZON을 넘었거나 NOTIFY 비트 31을 지정했거나 알 수 없는 모드인
 *           경우다. KW_EBUSY는 이미 등록된 작업이거나 취소됐지만 함수가 아직 반환하지 않은 경우다. KW_EPERM은 트리거가 모듈에 이
 *           동작을 허용하지 않는 경우다. KW_ENOTSUP은 KW_CFG_TRIG_SOFT=0에서 SOFT를 쓰거나 큐가 없는 트리거에서 WORK를 쓰는
 *           경우다. 등록된 작업을 검색하는 동안 인터럽트를 막는다. 다른 모든 작업보다 뒤의 프레임이면 즉시 끝에 넣는다. 반복
 *           작업은 모든 작업을 확인하고 나머지는 최대 max_jobs개를 확인한다. 한 작업을 같은 순간에 두 트리거에 등록하면 안 된다.
 *           모든 환경에서 호출할 수 있다.
 */
int kw_trig_post(kw_trig_t *t, kw_trig_job_t *j, uint32_t frame, uint32_t *got);

/**
 * \~english @brief The same for a frame counted from now.
 *           frames   1: the next frame, ... KW_CFG_TRIG_HORIZON Results as for kw_trig_post(), but never KW_ELATE; KW_EINVAL also
 *                    for frames == 0. Any context.
 * \~korean  @brief 지금부터 센 프레임에 같은 방식으로 등록한다.
 *           frames가 1이면 다음 프레임이며 최대 KW_CFG_TRIG_HORIZON까지다. 반환값은 kw_trig_post()와 같지만 KW_ELATE는 반환하지
 *           않으며 frames == 0일 때도 KW_EINVAL을 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_trig_post_in(kw_trig_t *t, kw_trig_job_t *j, uint32_t frames, uint32_t *got);

/**
 * \~english @brief Post a job from the next frame on: with period 1 and count 0 it runs in every frame until kw_trig_cancel().
 *           Results as for kw_trig_post_in(). Any context.
 * \~korean  @brief 다음 프레임부터 작업을 등록한다.
 *           period가 1이고 count가 0이면 kw_trig_cancel()까지 매 프레임 실행한다. 반환값은 kw_trig_post_in()과 같다. 모든
 *           환경에서 호출할 수 있다.
 */
static inline int kw_trig_attach(kw_trig_t *t, kw_trig_job_t *j, uint32_t *got) { return kw_trig_post_in(t, j, 1u, got); }

/**
 * \~english @brief Results of kw_trig_cancel().
 * \~korean  @brief kw_trig_cancel()의 반환값이다.
 */
enum {
    KW_TRIG_REMOVED = 0,        /**<
         * \~english @brief taken out before it ran; *from is the frame in which it would have run
         * \~korean  @brief 실행 전에 제거했다.
         *           *from은 실행할 예정이던 프레임이다.
         */
    KW_TRIG_RUNNING = 1,        /**<
         * \~english @brief it runs now, for the last time; *from is the frame after that.
         *           Its memory is free after kw_trig_job_wait()
         * \~korean  @brief 지금 마지막으로 실행 중이다.
         *           *from은 그다음 프레임이다. kw_trig_job_wait() 뒤에 메모리를 해제할 수 있다.
         */
    KW_TRIG_IDLE = 2            /**<
         * \~english @brief it was not posted; *from is not written
         * \~korean  @brief 등록되지 않은 작업이다.
         *           *from에는 쓰지 않는다.
         */
};

/**
 * \~english @brief Take back a job, repeated or not.
 *           The job must have been prepared with kw_trig_job_init(). While its function runs it cannot be posted again after this
 *           (KW_EBUSY), not even by the function.
 *           from   gets the first frame in which the job does not run any more. May be NULL KW_TRIG_REMOVED, KW_TRIG_RUNNING,
 *                  KW_TRIG_IDLE. Any context.
 * \~korean  @brief 반복 여부와 관계없이 작업을 취소한다.
 *           kw_trig_job_init()으로 준비한 작업이어야 한다. 취소 뒤 함수가 실행 중인 동안에는 함수 자신도 다시 등록할 수
 *           없다(KW_EBUSY). from은 더 이상 실행하지 않는 첫 프레임을 받으며 NULL이어도 된다. KW_TRIG_REMOVED, KW_TRIG_RUNNING,
 *           KW_TRIG_IDLE 중 하나를 반환한다. 모든 환경에서 호출할 수 있다.
 */
int kw_trig_cancel(kw_trig_job_t *j, uint32_t *from);

/**
 * \~english @brief Wait until the function of the job has returned, if it runs now.
 *           It does not wait for a job that is only posted.
 *           timeout   ticks, KW_NO_WAIT or KW_FOREVER KW_OK: this run is over, or none was at work. A repeated job goes on:
 *                     kw_trig_cancel() comes first when the memory is to be free. Else KW_ETIMEOUT, KW_EAGAIN, KW_EISR as for
 *                     kw_trig_wait(). Thread.
 * \~korean  @brief 작업 함수가 실행 중이면 반환할 때까지 기다린다.
 *           등록만 된 작업은 기다리지 않는다. timeout은 tick 수, KW_NO_WAIT 또는 KW_FOREVER다. 이번 실행이 끝났거나 실행 중이
 *           아니었으면 KW_OK다. 반복 작업은 계속되므로 메모리를 해제하려면 먼저 kw_trig_cancel()을 호출한다. 그 밖의 KW_ETIMEOUT,
 *           KW_EAGAIN, KW_EISR은 kw_trig_wait()와 같다. 스레드에서 호출한다.
 */
int kw_trig_job_wait(kw_trig_job_t *j, uint32_t timeout);

/* ---- several jobs in one frame -----------------------------------------
 * 한 프레임의 여러 작업 */
/**
 * \~english @brief A bundle: jobs, and a standing list, that start in the same frame or not at all.
 *           On the stack of the caller, who alone uses it; the fields are the kernel's. A bundle that is not wanted any more is
 *           just left: until kw_trig_txn_commit() the trigger knows nothing of it. Part of the module ABI.
 * \~korean  @brief 작업과 상시 목록을 묶어 같은 프레임에 모두 시작하거나 하나도 시작하지 않는다.
 *           호출자 스택에 두고 호출자만 사용하며 필드는 커널 전용이다. kw_trig_txn_commit() 전에는 트리거에 반영되지 않으므로
 *           필요 없어진 묶음은 그냥 버리면 된다. 모듈 ABI에 포함된다.
 */
typedef struct kw_trig_txn {
    kw_trig_t *trig;
    kw_trig_job_t *h[2], *tl[2];        /**<
         * \~english @brief first and last job: without, with KW_TRIG_F_FIRST
         * \~korean  @brief KW_TRIG_F_FIRST가 없는 작업과 있는 작업 각각의 첫 작업과 마지막 작업
         */
    const kw_trig_set_t *set;           /**<
         * \~english @brief counts if has_set
         * \~korean  @brief has_set일 때만 유효함
         */
    uint8_t n_hard, n_soft;             /**<
         * \~english @brief jobs of the ISR stage, of the soft stage
         * \~korean  @brief ISR 단계와 소프트 단계의 작업 수
         */
    uint8_t n_rep_hard, n_rep_soft;     /**<
         * \~english @brief repeated ones among them
         * \~korean  @brief 그중 반복 작업 수
         */
    uint8_t has_set;
    int8_t err;                         /**<
         * \~english @brief why the first kw_trig_txn_add() that failed did so
         * \~korean  @brief kw_trig_txn_add()가 처음 실패한 이유
         */
    uint8_t rsv[2];
} kw_trig_txn_t;

/**
 * \~english @brief Make *x, whose content may be anything, an empty bundle for the trigger.
 *           Any context.
 * \~korean  @brief 기존 내용과 관계없이 *x를 이 트리거의 빈 묶음으로 만든다.
 *           모든 환경에서 호출할 수 있다.
 */
void kw_trig_txn_begin(kw_trig_txn_t *x, kw_trig_t *t);

/**
 * \~english @brief Add a job.
 *           It must have been prepared with kw_trig_job_init(), and as long as the bundle is to be committed no other call may
 *           post or prepare it, or add it to another bundle: the bundle uses its memory. In their frame the jobs of a bundle run
 *           in the order in which they were added, those with KW_TRIG_F_FIRST first. No lock is taken; the call looks at each job
 *           that was added before. KW_OK. Else the job is not in the bundle, and kw_trig_txn_commit() will refuse the bundle with
 *           the same result, so that only its result has to be looked at: KW_EBUSY: the job is posted, or in this bundle,
 *           already, or another call has posted a job of this bundle since it was added: the bundle has to be made anew. While
 *           its function runs a job for one frame may be added, by the function or by others, but not a repeated one that has
 *           runs left (kw_trig_post() takes that); KW_ENOSPC: more than 255 jobs; KW_EINVAL, KW_EPERM, KW_ENOTSUP as for
 *           kw_trig_post(). A job of the bundle that another call has posted against the rule is found here or by
 *           kw_trig_txn_commit(), except while that call runs at the same moment as this one: that can damage the line of the
 *           trigger. Any context.
 * \~korean  @brief 작업을 추가한다.
 *           kw_trig_job_init()으로 준비한 작업이어야 한다. 묶음이 작업의 메모리를 사용하므로 커밋할 예정인 동안에는 다른 호출에서
 *           이 작업을 등록하거나 준비하거나 다른 묶음에 추가하면 안 된다. 해당 프레임에서 KW_TRIG_F_FIRST가 있는 작업부터 각각
 *           추가한 순서대로 실행한다. 잠금을 잡지 않고 앞서 추가한 작업을 모두 확인한다. 성공하면 KW_OK다. 실패하면 작업이 묶음에
 *           들어가지 않고 kw_trig_txn_commit()도 같은 결과로 거부하므로 커밋 결과만 확인해도 된다. 이미 등록됐거나 이 묶음에 들어
 *           있거나 다른 호출이 묶음에 추가된 작업을 따로 등록했다면 KW_EBUSY다. 묶음을 새로 만들어야 한다. 일회성 작업은 함수
 *           실행 중에 함수 자신이나 다른 코드가 추가할 수 있다. 실행 횟수가 남은 반복 작업은 추가할 수 없다(kw_trig_post()에서는
 *           가능하다). 255개를 넘으면 KW_ENOSPC다. KW_EINVAL, KW_EPERM, KW_ENOTSUP은 kw_trig_post()와 같다. 규칙을 어기고 다른
 *           호출이 묶음에 든 작업을 등록하면 여기나 kw_trig_txn_commit()에서 감지한다. 단, 그 호출과 이 호출이 동시에 실행되면
 *           감지하지 못하고 트리거의 대기열이 손상될 수 있다. 모든 환경에서 호출할 수 있다.
 */
int kw_trig_txn_add(kw_trig_txn_t *x, kw_trig_job_t *j);

/**
 * \~english @brief Let the bundle replace the standing list as well, from its frame on: the groups of its jobs are already those
 *           of the new list.
 *           set   as for kw_trig_set_swap(). A second call takes the place of the first Any context.
 * \~korean  @brief 묶음의 프레임부터 상시 목록도 교체한다.
 *           묶음의 작업 그룹에는 이미 새 목록을 적용한다. set은 kw_trig_set_swap()과 같다. 두 번째 호출이 첫 호출을 대체한다.
 *           모든 환경에서 호출할 수 있다.
 */
void kw_trig_txn_set(kw_trig_txn_t *x, const kw_trig_set_t *set);

/**
 * \~english @brief Post the bundle for a frame: all of it or, with any result but KW_OK, nothing.
 *             frame   absolute number, at most KW_CFG_TRIG_HORIZON after kw_trig_frame()
 *           got     gets the frame. May be NULL KW_OK: every job is posted as if by kw_trig_post(), and the bundle is empty
 *                   again. That one of the jobs is dropped later does not take the others back. Else the bundle stays as it was,
 *                   and can be committed for another frame: the result of kw_trig_txn_add() that failed; KW_ELATE, KW_EINVAL,
 *                   KW_ENOSPC as for kw_trig_post(), about all jobs together; KW_EBUSY: a job was cancelled while its function
 *                   runs, which has not returned yet, or has been posted by another call since it was added: after that the
 *                   bundle has to be made anew; or a frame runs, another list replaces the one of this frame in the next, and
 *                   this bundle has a list for a later frame: it can be committed as it is when the running frame has ended. The
 *                   frame whose ISR stage runs is open for a bundle that has only SOFT jobs and no list. With a list: it replaces
 *                   the standing list in that frame, also if that is far ahead. The old one is free when kw_trig_done() has
 *                   reached the frame before it, if no other list is committed until then. Only one replacement can wait. One for
 *                   the next frame is in force as soon as no frame runs (kw_trig_done() == kw_trig_frame()), although its frame
 *                   has not started: a list for a later frame does not take it back but comes behind it. It runs in its frames
 *                   and is free when kw_trig_done() has reached the frame before that of this bundle. Only a list for the same
 *                   frame takes its place; then it was never used and is free at once. Any other replacement that still waits is
 *                   taken back by this one: its list was never used and is free at once, and the list that it was to replace
 *                   stays in use until the frame of this bundle. Who cannot tell the two cases apart waits for the later moment:
 *                   after KW_OK every list that was given before is free when kw_trig_done() has reached the frame before that of
 *                   this bundle, if no other list is committed until then. Lists for frames behind the next one should all come
 *                   from one owner, who knows which one was the last. Interrupts are masked while the posted jobs, max_jobs at
 *                   the most, are searched and those of the bundle are put in line. For a frame behind those of all posted jobs
 *                   only the latter counts. Any context.
 * \~korean  @brief 프레임에 묶음 전체를 등록한다.
 *           KW_OK 외의 결과면 아무것도 등록하지 않는다. frame은 절대 번호로 kw_trig_frame()에서 최대 KW_CFG_TRIG_HORIZON
 *           뒤까지다. got은 프레임을 받으며 NULL이어도 된다. KW_OK이면 각 작업은 kw_trig_post()로 등록한 것과 같고 묶음은 다시
 *           비워진다. 나중에 한 작업이 버려져도 나머지를 취소하지 않는다. 실패하면 묶음은 그대로여서 다른 프레임에 커밋할 수
 *           있다. 앞서 kw_trig_txn_add()가 실패했다면 그 결과를 반환한다. KW_ELATE, KW_EINVAL, KW_ENOSPC는 kw_trig_post()와
 *           같으며 전체 작업을 기준으로 판단한다. 실행 중 취소된 작업의 함수가 아직 반환하지 않았거나 묶음에 추가된 뒤 다른
 *           호출이 등록했다면 KW_EBUSY이며 묶음을 새로 만들어야 한다. 현재 프레임이 실행 중이고 다음 프레임에 목록 교체가 예정돼
 *           있는데 묶음의 목록은 그보다 뒤의 프레임에 해당해도 KW_EBUSY다. 이때는 현재 프레임이 끝나면 그대로 커밋할 수 있다.
 *           SOFT 작업만 있고 목록이 없는 묶음은 ISR 단계가 진행 중인 프레임에도 등록할 수 있다. 목록이 있으면 아무리 먼 미래의
 *           프레임이라도 그 프레임에서 상시 목록을 교체한다. 그때까지 다른 목록이 커밋되지 않으면 kw_trig_done()이 직전 프레임에
 *           도달할 때 이전 목록을 해제할 수 있다. 교체는 하나만 대기할 수 있다. 다음 프레임의 교체는 해당 프레임이 시작되기
 *           전이라도 실행 중인 프레임이 없어지면(kw_trig_done() == kw_trig_frame()) 즉시 적용된다. 그보다 뒤의 프레임에 넣은
 *           목록은 이를 취소하지 않고 뒤에 이어진다. 먼저 적용된 목록은 해당 프레임들에서 실행되고 kw_trig_done()이 이 묶음의
 *           직전 프레임에 도달하면 해제할 수 있다. 같은 프레임의 목록만 이를 대체할 수 있다. 이때는 한 번도 사용하지 않았으므로
 *           즉시 해제할 수 있다. 그 밖에 아직 대기 중인 교체는 이번 요청이 취소한다. 취소된 목록은 사용한 적이 없어 바로 해제해도
 *           되고 교체 대상이던 목록은 이 묶음의 프레임까지 계속 쓴다. 두 경우를 구분할 수 없으면 더 늦은 시점까지 기다린다. KW_OK
 *           뒤에 다른 목록이 커밋되지 않았다면 kw_trig_done()이 이 묶음 직전 프레임에 도달할 때까지 앞서 전달한 목록을 모두
 *           해제할 수 있게 된다. 다음 프레임보다 뒤의 목록은 어느 것이 마지막인지 아는 소유자 한 명이 모두 제공하는 것이 좋다.
 *           이미 등록된 작업을 최대 max_jobs개까지 검색하고 묶음의 작업을 대기열에 넣는 동안 인터럽트를 막는다. 등록된 모든
 *           작업보다 뒤의 프레임이면 대기열에 넣는 시간만 든다. 모든 환경에서 호출할 수 있다.
 */
int kw_trig_txn_commit(kw_trig_txn_t *x, uint32_t frame, uint32_t *got);

#if KW_CFG_MODULES
/* ---- unload of a module ------------------------------------------------
 * 모듈 언로드 */
/**
 * \~english @brief For the module loader: take out of all triggers what lies in [lo, hi).
 *             - A job whose object, function or argument lies there is taken back like by kw_trig_cancel(). So a job of the
 *             firmware
 *               that wakes a thread of the module goes, too.
 *             - A standing list that lies there, or whose entries do, gives way to an empty list; one that still waits for its
 *             frame does
 *               so in that frame. The functions and arguments of the entries of another list are not looked at.
 *             - A trigger that lies there, or whose kw_trig_cfg_t does, is taken out of the register, and all jobs that were
 *             posted to it,
 *               the firmware's as well, are idle afterwards: kw_trig_cancel() returns KW_TRIG_IDLE for them. Its owner has
 *               switched its
 *               source off before. Threads of others in kw_trig_wait() on it are left waiting; kw_thread_scan_range() counts
 *               them.
 *           Returns the number of jobs taken back; or -1 while one of these jobs or lists runs, or a stage of such a trigger has
 *           not ended: call again, a running job is not repeated any more. Interrupts are masked while the jobs of one trigger
 *           are searched. Thread context, does not block.
 * \~korean  @brief 모듈 로더가 모든 트리거에서 [lo, hi)에 속한 항목을 제거할 때 쓴다.
 *           작업 객체, 함수 또는 인자가 해당 범위에 있으면 kw_trig_cancel()처럼 취소한다. 따라서 모듈 스레드를 깨우는 펌웨어
 *           작업도 제거된다. 상시 목록이나 그 항목이 범위 안에 있으면 빈 목록으로 교체한다. 아직 프레임을 기다리는 목록은 그
 *           프레임에서 교체한다. 다른 목록의 항목에 있는 함수와 인자는 검사하지 않는다. 트리거나 그 kw_trig_cfg_t가 범위 안에
 *           있으면 등록을 해제한다. 거기에 등록된 펌웨어 작업을 포함한 모든 작업은 유휴 상태가 되며 kw_trig_cancel()이
 *           KW_TRIG_IDLE을 반환한다. 소유자가 먼저 발생원을 꺼 두어야 한다. 이 트리거에서 kw_trig_wait() 중인 다른 소유자의
 *           스레드는 계속 기다리며 kw_thread_scan_range()가 이를 센다. 취소한 작업 수를 반환한다. 대상 작업이나 목록이 실행
 *           중이거나 대상 트리거의 단계가 끝나지 않았으면 -1을 반환하므로 다시 호출한다. 실행 중인 작업은 더 이상 반복하지
 *           않는다. 트리거 하나의 작업을 검색하는 동안 인터럽트를 막는다. 스레드에서 호출하며 대기하지 않는다.
 */
int kw_trig_purge_range(uintptr_t lo, uintptr_t hi);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_TRIG_H / KW_TRIG_H 끝 */
