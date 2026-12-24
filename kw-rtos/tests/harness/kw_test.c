/* Runs the table kw_tests[] of one area in the thread "runner" on the simulated cores.
 * scripts/kwtest.py reads the output: it needs the summary line as the last line and exit status 0. */
#include <time.h>
#include <unistd.h>
#include "kw_test.h"
#include "kw/kw_arch.h"

/* KW_TEST_FW comes from kw_add_host_test(): 1 when the component fw is in the list of the executable. */
#if KW_TEST_FW
#include "kw/kw_fw.h"
#endif

/* A hang is a failure after TIME_LIMIT seconds. No alarm(): it would also count the time in which the whole
 * process was stopped from outside (SIGSTOP, a sleeping computer). One turn of the main thread therefore
 * counts for STEP_LIMIT seconds at most. The limit of kwtest.py is longer than this one. */
#define TIME_LIMIT 120.0
#define STEP_LIMIT 2.0

int kw_test_checks, kw_test_failures;
kw_thread_t runner_thread;
static uint32_t runner_stack[1024];

void kw_test_fail(const char *file, int line, const char *condition)
{
    (void)__atomic_add_fetch(&kw_test_failures, 1, __ATOMIC_RELAXED);
    printf("  FAIL %s:%d: %s\n", file, line, condition);
    fflush(stdout);
}

__attribute__((weak)) void kw_test_boot(void) { }
__attribute__((weak)) void kw_test_area_init(void) { }

static void runner(void *arg)
{
    unsigned i;

    (void)arg;
    kw_test_area_init();
    for (i = 0; i < kw_ntests; i++) {
        int before = kw_test_failures;
        printf("%-28s", kw_tests[i].name);
        fflush(stdout);
        kw_tests[i].fn();
        if (kw_test_failures == before)
            printf("ok\n");
        else                    /* the messages of the checks have ended the line with the name */
            printf("%-28sFAILED\n", kw_tests[i].name);
    }
    CHECK(kw_thread_stack_unused(&runner_thread) > 0);
    printf("\n%d cores, %d checks, %d failures\n", NCORES, kw_test_checks, kw_test_failures);
    fflush(stdout);
    exit(kw_test_failures ? 1 : 0);
}

static double now(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(void)
{
    double counted = 0.0, before;

    kw_kernel_init();
#if KW_TEST_FW
    kw_fw_init();
#endif
    kw_test_boot();
    if (kw_thread_create(&runner_thread, "runner", runner, NULL, runner_stack,
                         sizeof(runner_stack), 10, KW_AFFINITY_ANY) != KW_OK) {
        printf("runner thread create failed\n");
        return 2;
    }
    before = now();
    kw_sim_boot(NCORES);
    kw_sim_start_ticker(300);
    while (counted < TIME_LIMIT) {
        double t, step;

        sleep(1);                               /* returns early on a signal: the clock counts, not the turns */
        t = now();
        step = t - before;
        counted += step < STEP_LIMIT ? step : STEP_LIMIT;
        before = t;
    }
    printf("\nTIMEOUT: no end after %.0f s\n", TIME_LIMIT);
    fflush(stdout);
    _exit(1);                                   /* no exit handlers: the cores are still running */
}
