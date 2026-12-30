/* kw-rtos SMP demo.
 *
 * - workers of equal priority: by default, pick a core by load at creation and round-robin there
 * - sensor actor:   pinned to core 1 (core 0 when there is no other), samples on
 *                   a periodic time event and publishes a pooled event
 * - logger actor:   subscribes to the samples; a line on the console for every hundredth
 *
 * Boot flow, the one of every firmware: core 0 runs main(), brings the console up with kw_dev_init(0), creates the
 * threads, starts the other cores with kw_arch_start_secondaries() and enters the scheduler. No thread runs before that
 * last call, on any core. A board without a console runs the same demo in silence.
 * kw-rtos SMP 데모다. 기본 설정에서는 생성할 때 부하에 따라 코어를 고르고 같은 우선순위의 작업 스레드가 그 코어에서 번갈아 실행한다. 센서 액터는
 * 코어 1(다른 코어가 없으면 0)에 고정하고 주기적 시간 이벤트에 맞춰 샘플을 얻어 풀의 이벤트를 발행한다. 로거 액터는 샘플을
 * 구독하고 100개마다 콘솔에 한 줄을 출력한다. 부팅 순서는 모든 펌웨어와 같다. 코어 0이 main()을 실행해 kw_dev_init(0)으로
 * 콘솔을 켜고 스레드를 만든 뒤 kw_arch_start_secondaries()로 나머지 코어를 시작하고 스케줄러에 진입한다. 마지막 호출 전에는
 * 어느 코어에서도 스레드가 실행되지 않는다. 콘솔이 없는 보드는 출력 없이 같은 데모를 실행한다. */
#include <kw/console.h>
#include <kw/device.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_fault.h>
#include <kw/kw_fw.h>

/* Relative to the lowest, because a board chooses the number of levels. The sensor, whose samples have a period, comes
 * before everything else; the workers are always ready to run.
 * 우선순위 단계 수를 보드가 정하므로 최저 우선순위를 기준으로 한다. 주기적으로 샘플을 얻는 센서가 가장 먼저 실행된다. 작업
 * 스레드는 항상 실행 준비 상태다. */
#define SENSOR_PRIO (KW_PRIO_LOWEST / 4)
#define LOGGER_PRIO (KW_PRIO_LOWEST / 2)
#define WORKER_PRIO (KW_PRIO_LOWEST - 2)
_Static_assert(SENSOR_PRIO < LOGGER_PRIO && LOGGER_PRIO <= WORKER_PRIO && WORKER_PRIO < KW_PRIO_LOWEST,
               "every KW_CFG_PRIO_LEVELS must give the threads of the demo this order");
#define SENSOR_CORE (KW_CFG_NUM_CORES > 1 ? 1 : 0)

/* ---- plain threads -----------------------------------------------------
 * 일반 스레드 */
#define NWORKERS 20
static kw_thread_t workers[NWORKERS];
static uint32_t worker_stacks[NWORKERS][128];
static kw_mutex_t stats_lock;
/* Rounds of the workers on each core. KW_USED: nothing in the image reads it, only a debugger or the test that runs the
 * demo on the simulator.
 * 코어별 작업 스레드의 반복 횟수다. 이미지 안에서는 읽지 않고 디버거나 시뮬레이터에서 데모를 실행하는 테스트만 읽으므로
 * KW_USED를 붙인다. */
KW_USED uint32_t work_done[KW_CFG_NUM_CORES];

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        volatile uint32_t i;
        for (i = 0; i < 10000; i++) { }         /* CPU-bound work / CPU 연산 위주의 작업 */
        kw_mutex_lock(&stats_lock, KW_FOREVER);
        work_done[kw_core_id()]++;
        kw_mutex_unlock(&stats_lock);
    }
}

/* ---- event-driven part -------------------------------------------------
 * 이벤트 기반 부분 */
enum { SIG_SAMPLE_TICK = KW_SIG_USER, SIG_SAMPLE };
typedef struct { kw_event_t super; uint32_t value; kw_tick_t when; } sample_evt_t;

typedef struct { kw_actor_t super; kw_tevent_t tick; uint32_t seq; } sensor_t;
typedef struct { kw_actor_t super; } logger_t;

static sensor_t sensor;
static logger_t logger;
KW_USED uint32_t samples_received, last_sample;         /* as work_done / work_done과 같다. */
static const kw_event_t *sensor_q[8], *logger_q[16];
static uint32_t sensor_stack[192], logger_stack[192];
static void *event_pool[16][4];

static int sensor_run(kw_actor_t *a, const kw_event_t *e)
{
    sensor_t *me = (sensor_t *)a;
    switch (e->sig) {
    case KW_SIG_ENTRY:
        kw_tevent_init(&me->tick, a, SIG_SAMPLE_TICK);
        kw_tevent_arm(&me->tick, KW_MS(10), KW_MS(10));
        return KW_HANDLED;
    case SIG_SAMPLE_TICK: {
        sample_evt_t *s = (sample_evt_t *)kw_event_new(sizeof(*s), SIG_SAMPLE);
        if (s) {
            s->value = me->seq++;
            s->when = kw_tick_get();
            kw_publish(&s->super);
        }
        return KW_HANDLED;
    }
    }
    return KW_IGNORED;
}

#define LINE_EVERY 100u         /* samples: a line per second / 샘플은 1초에 한 줄씩 출력한다. */

static void print_sample(uint32_t n)
{
    char line[12];                      /* ten digits and the line feed / 숫자 10자리와 줄바꿈 */
    uint32_t i = sizeof line;

    line[--i] = '\n';
    do {
        line[--i] = (char)('0' + n % 10u);
        n /= 10u;
    } while (n != 0u);
    kw_console_write("sample ", 7);
    kw_console_write(line + i, sizeof line - i);
}

static int logger_run(kw_actor_t *a, const kw_event_t *e)
{
    (void)a;
    if (e->sig == SIG_SAMPLE) {
        samples_received++;
        last_sample = ((const sample_evt_t *)e)->value;
        if (last_sample % LINE_EVERY == 0u)
            print_sample(last_sample);
        return KW_HANDLED;
    }
    return KW_IGNORED;
}

/* ---- a fault -----------------------------------------------------------
 * fault 처리 */
#ifdef KW_DT_CONSOLE
/* Prints the record. A thread that crashed ends, and the rest of the demo goes on.
 * 기록을 출력한다. 비정상 종료된 스레드는 끝나고 데모의 나머지 부분은 계속 실행한다. */
int kw_fault_hook(const kw_fault_info_t *info)
{
    kw_fault_print(info, kw_console_fault_putc, NULL);
    kw_console_fault_end();
    return KW_FAULT_KILL_THREAD;
}
#endif

/* ---- boot --------------------------------------------------------------
 * 부팅 */
int main(void)
{
    uint32_t i;

    kw_kernel_init();
#if KW_CFG_DRIVER_MODEL
    (void)kw_dev_init(0);               /* the console, and what it needs / 콘솔과 그 동작에 필요한 항목 */
#endif
    kw_console_puts("kw-rtos smp_demo\n");
    kw_fw_init();

    kw_mutex_init(&stats_lock);
    for (i = 0; i < NWORKERS; i++)
        if (kw_thread_create(&workers[i], "worker", worker, 0, worker_stacks[i],
                             sizeof(worker_stacks[i]), WORKER_PRIO,
                             KW_AFFINITY_ANY) != KW_OK)
            kw_fatal_hook(2, &workers[i]);

    if (kw_fw_pool_add(event_pool, sizeof(event_pool[0]), 16) != KW_OK ||
        kw_actor_start(&sensor.super, "sensor", SENSOR_PRIO, KW_CORE(SENSOR_CORE),
                       sensor_stack, sizeof(sensor_stack), sensor_q, 8,
                       sensor_run) != KW_OK ||
        kw_actor_start(&logger.super, "logger", LOGGER_PRIO, KW_AFFINITY_ANY,
                       logger_stack, sizeof(logger_stack), logger_q, 16,
                       logger_run) != KW_OK)
        kw_fatal_hook(2, NULL);
    kw_subscribe(&logger.super, SIG_SAMPLE);

    (void)kw_arch_start_secondaries();  /* a core that does not answer is left out / 응답하지 않는 코어는 제외한다. */
    kw_kernel_start();                  /* never returns / 반환하지 않는다 */
    return 0;
}
