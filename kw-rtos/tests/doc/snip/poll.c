/* doc/kernel/poll.md: one thread, several sources.
 * doc/kernel/poll.md의 예제다. 스레드 하나가 여러 곳을 살핀다. */
#include "doc_snip.h"

static kw_msgq_t commands;
static uint32_t commands_buf[4];
static kw_sem_t stop;
static kw_thread_t server;
static uint32_t server_stack[256] __attribute__((aligned(8)));

/* doc:begin server */
static void server_main(void *arg)
{
    kw_poll_event_t ev[2];
    uint32_t command;

    (void)arg;
    kw_poll_event_init(&ev[0], KW_POLL_MSGQ, &commands, 0);
    kw_poll_event_init(&ev[1], KW_POLL_SEM, &stop, 0);
    for (;;) {
        (void)kw_poll(ev, 2, KW_FOREVER);                   /* sleeps until one of them is ready
                                                             * 하나라도 준비될 때까지 잠든다. */
        while (ev[0].ready && kw_msgq_recv(&commands, &command, KW_NO_WAIT) == KW_OK)
            doc_print("command %u\n", command);             /* poll takes nothing: we do, without waiting
                                                             * poll은 아무것도 가져가지 않는다. 호출자가 대기 없이 직접
                                                             * 가져간다. */
        if (ev[1].ready && kw_sem_take(&stop, KW_NO_WAIT) == KW_OK)
            break;
    }
    doc_print("stopped\n");
}
/* doc:end server */

void doc_main(void)
{
    uint32_t c;

    kw_msgq_init(&commands, commands_buf, sizeof commands_buf[0], 4);
    kw_sem_init(&stop, 0, 1);
    (void)kw_thread_create(&server, "server", server_main, NULL, server_stack, sizeof server_stack, 2, KW_AFFINITY_ANY);
    for (c = 1; c <= 3; c++)
        (void)kw_msgq_send(&commands, &c, KW_FOREVER);
    while (kw_msgq_count(&commands) != 0u)
        (void)kw_thread_sleep(1);
    (void)kw_sem_give(&stop);
    (void)kw_thread_join(&server, KW_FOREVER);
}
