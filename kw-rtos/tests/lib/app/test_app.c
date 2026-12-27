/* The applications of a firmware: start, arguments, exit codes, and kw_app_exit() from a thread that is none.
 * 펌웨어 앱의 시작, 인수, 종료 코드와 앱이 아닌 스레드에서의 kw_app_exit() 호출을 검사한다. */
#include <kw/app.h>
#include <kw/drivers/serial.h>
#include "kw_test.h"

extern kw_sem_t second_go;
kw_sem_t second_go;

static uint32_t seen_argc, seen_name, seen_end;
static kw_thread_t helper;
static uint32_t helper_stack[1024] __attribute__((aligned(16)));

static void helper_main(void *arg)
{
    (void)arg;
    kw_app_exit(5);
}

static __attribute__((noinline)) void leave(int code)
{
    if (code != 0)
        kw_app_exit(code);
}

static int own_main(int argc, char **argv)
{
    seen_argc = (uint32_t)argc;
    seen_name = strcmp(argv[0], "fifteen-letters") == 0;
    seen_end = argv[argc] == NULL;
    if (kw_thread_create(&helper, "helper", helper_main, NULL, helper_stack, sizeof helper_stack, 3, KW_AFFINITY_ANY) != KW_OK ||
        kw_thread_join(&helper, KW_FOREVER) != KW_OK)
        return 1;
    leave(42);
    return 2;
}
KW_APP("fifteen-letters", 0, own_main, 4096, 0);

static int32_t result_of(const char *name)
{
    uint32_t i;

    for (i = 0; i < 5000u && kw_app_result(name) == KW_APP_RUNNING; i++)
        (void)kw_thread_sleep(1);
    return kw_app_result(name);
}

static void test_apps(void)
{
    kw_sem_init(&second_go, 0, 1);
    CHECK(kw_app_result("second") == KW_APP_RUNNING && kw_app_result("fifteen-letters") == KW_APP_RUNNING);
    CHECK(kw_app_result("secon") == KW_ENOENT && kw_app_result("secondo") == KW_ENOENT && kw_app_result("") == KW_ENOENT);
    CHECK(kw_apps_start() == 3);
    CHECK(result_of("fifteen-letters") == 42);
    CHECK(seen_argc == 1u && seen_name == 1u && seen_end == 1u);
    CHECK(result_of("hello") == 1);                         /* this board has no console / 이 보드에는 콘솔이 없다. */
    CHECK(kw_console_dev() == NULL && kw_printf("%d\n", 1) == KW_ENODEV);
    CHECK(kw_app_result("second") == KW_APP_RUNNING);
    CHECK(kw_sem_give(&second_go) == KW_OK && result_of("second") == -1);
    CHECK(kw_app_result("fifteen-letters") == 42);          /* the end of the other two has changed nothing
                                                             * 다른 둘이 끝나도 달라진 것은 없다. */
}

KW_TESTS_BEGIN
    KW_TEST(test_apps)
KW_TESTS_END
