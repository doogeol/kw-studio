/* The image of tests/tools/test_zero_cost.py: a firmware that uses component diag wherever a header allows it without a
 * condition. With MARKS=0 it has none of these lines.
 * tests/tools/test_zero_cost.py의 이미지다. 헤더에서 조건 없이 허용하는 모든 곳에서 diag 구성 요소를 쓰는 펌웨어다.
 * MARKS=0이면 이 줄들이 모두 빠진다. */
#include <kw/boot.h>
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/diag.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/log.h>
#include <kw/port.h>
#include <kw/recovery.h>
#include <kw/supervise.h>
#if KW_CFG_SHELL
#include <kw/device.h>
#include <kw/kw_shell.h>
#endif

int main(void);
static kw_thread_t worker;
static uint32_t worker_stack[128];
static volatile uint32_t rounds;

#if MARKS
KW_COUNTER(loops);
KW_COUNTER(wakes);
KW_PORT_TODO("test.file");
#endif

static void work(void *arg)
{
#if MARKS
    int client = kw_sup_register("worker", 1000);
#else
    int client = 0;                 /* else the compiler picks another register for nothing
                                     * 그렇지 않으면 컴파일러가 불필요하게 다른 레지스터를 고른다. */
#endif

    (void)arg;
    for (;;) {
        rounds++;
        kw_thread_sleep(10);
#if MARKS
        KW_COUNT(loops);
        KW_COUNT(wakes);
        KW_LOG_ERR("round %u", rounds);
        KW_LOG_DBG("nothing to say");
        kw_sup_checkin(client);
        kw_crash_healthy();
        if (kw_recovery_level() != 0u || kw_crash_resets() != 0u || kw_crash_get(NULL) != NULL)
            (void)kw_crash_clear();
#else
        (void)client;
#endif
    }
}

#if KW_CFG_SHELL
static char put_last;
static void put(void *ctx, char c) { (void)ctx; put_last = c; }
static kw_shell_t shell;

static void start_shell(void)
{
    static const kw_shell_io_t io = { .putc = put };

    (void)kw_dev_init(0);           /* a firmware with a console has started its devices: the list of them is in the image
                                     * 콘솔이 있는 펌웨어는 장치를 이미 시작했다. 장치 목록은 이미지에 있다. */
    kw_shell_init(&shell, &io);
    kw_shell_feed(&shell, '\n');
}
#else
static void start_shell(void) { }
#endif

int main(void)
{
    kw_kernel_init();
#if MARKS
    if (kw_diag_init() != 0u)
        rounds = 1000u;
    if (kw_sup_start(NULL, 100) != KW_OK)
        rounds = 2000u;
#endif
    start_shell();
    (void)kw_thread_create(&worker, "worker", work, NULL, worker_stack, sizeof(worker_stack), 2, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
