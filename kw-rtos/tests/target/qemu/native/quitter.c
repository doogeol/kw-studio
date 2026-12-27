/* An application that ends with kw_app_exit() below its main function, with a second thread that ends the same way before:
 * only the code of the first thread is the exit code.
 * 주 함수 아래에서 kw_app_exit()로 끝나는 애플리케이션이다. 두 번째 스레드가 먼저 같은 방식으로 종료해도 첫 스레드의 코드만
 * 종료 코드가 된다. */
#include <kw/app.h>

static kw_thread_t helper;
static uint32_t helper_stack[80] __attribute__((aligned(16)));

static void helper_main(void *arg)
{
    (void)arg;
    kw_app_exit(99);
}

static __attribute__((noinline)) void inner(int code)
{
    if (code != 0)
        kw_app_exit(code);
}

static __attribute__((noinline)) int outer(int code)
{
    inner(code);
    return 1;
}

static int quitter_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (kw_thread_create(&helper, "helper", helper_main, NULL, helper_stack, sizeof helper_stack, 2, KW_AFFINITY_ANY) != KW_OK ||
        kw_thread_join(&helper, KW_FOREVER) != KW_OK)
        return 1;
    return outer(7);
}
KW_APP("quitter", 2, quitter_main, 512, 3);
