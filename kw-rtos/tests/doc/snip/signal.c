/* doc/kernel/poll.md: one thread raises a signal with a result, another one waits for it and takes it down.
 * doc/kernel/poll.md의 예제다. 한 스레드가 결과와 함께 신호를 올리고 다른 스레드가 기다렸다가 내린다. */
#include "doc_snip.h"

/* doc:begin raise */
static kw_sem_t start;
static kw_poll_signal_t erased;                     /* "the sector is erased", with the result of the work
                                                     * 작업 결과와 함께 "섹터를 지웠다"는 신호를 보낸다. */

static void eraser_main(void *arg)
{
    static const int result[2] = { KW_OK, KW_EIO };

    (void)arg;
    for (uint32_t i = 0; i < 2; i++) {
        (void)kw_sem_take(&start, KW_FOREVER);      /* the next job only when the last result was read
                                                     * 이전 결과를 읽어야 다음 작업을 시작한다. */
        (void)kw_thread_sleep(KW_MS(5));            /* here the work is done / 여기서 작업을 마친다. */
        (void)kw_poll_signal_raise(&erased, result[i]);
    }
}
/* doc:end raise */

/* doc:begin wait */
static int erase(void)
{
    kw_poll_event_t ev;
    int result;

    kw_poll_signal_reset(&erased);                  /* down before the job starts: an old result is not taken for the new one
                                                     * 이전 결과를 새 결과로 오인하지 않도록 작업 시작 전에 신호를 내린다. */
    (void)kw_sem_give(&start);
    kw_poll_event_init(&ev, KW_POLL_SIGNAL, &erased, 0);
    result = kw_poll(&ev, 1, KW_MS(500));           /* more events of any kind could stand beside it
                                                     * 다른 종류의 이벤트도 함께 둘 수 있다. */
    return result == KW_OK ? erased.result : result;
}
/* doc:end wait */

static kw_thread_t eraser;
static uint32_t eraser_stack[256] __attribute__((aligned(8)));

void doc_main(void)
{
    kw_poll_event_t ev;

    kw_sem_init(&start, 0, 1);
    kw_poll_signal_init(&erased);
    (void)kw_thread_create(&eraser, "eraser", eraser_main, NULL, eraser_stack, sizeof eraser_stack, 2, KW_AFFINITY_ANY);
    /* doc:begin use */
    doc_print("first: %d\n", erase());
    doc_print("second: %d\n", erase());
    kw_poll_event_init(&ev, KW_POLL_SIGNAL, &erased, 0);
    doc_print("still up: %d\n", kw_poll(&ev, 1, KW_NO_WAIT));       /* poll takes nothing: KW_OK until the reset
         * poll은 아무것도 가져가지 않아 리셋할 때까지 KW_OK다. */
    kw_poll_signal_reset(&erased);
    doc_print("after the reset: %d\n", kw_poll(&ev, 1, KW_NO_WAIT));
    /* doc:end use */
    (void)kw_thread_join(&eraser, KW_FOREVER);
}
