/* An application that prints without an end, from two threads: the loader ends it in the middle of a line, one thread
 * with the line lock in its hands and the other one waiting for it.
 * 두 스레드에서 계속 출력하는 애플리케이션이다. 한 스레드가 줄 잠금을 잡고 다른 스레드가 기다리는 동안 로더가 줄 중간에서
 * 종료한다. */
#include <kw/app.h>

static kw_thread_t second;
static uint32_t second_stack[128] __attribute__((aligned(16)));

static void talk(void *arg)
{
    uint32_t i;

    for (i = 0;; i++)
        (void)kw_printf("[%s %04lu 0123456789 0123456789 0123456789 0123456789]\n", (const char *)arg, (unsigned long)i % 10000u);
}

static int talker_main(int argc, char **argv)
{
    (void)argc;
    if (kw_thread_create(&second, "second", talk, (void *)(uintptr_t)"second", second_stack, sizeof second_stack, 4,
                         KW_AFFINITY_ANY) == KW_OK)
        talk(argv[0]);
    return 1;
}
KW_APP("talker", 1, talker_main, 512, 4);
