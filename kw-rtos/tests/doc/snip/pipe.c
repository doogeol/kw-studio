/* doc/kernel/data-passing.md: a stream of bytes through a pipe; the borders of the writes are not kept.
 * doc/kernel/data-passing.md의 예제다. 파이프가 바이트 스트림을 전달하며 각 쓰기 사이의 경계는 유지하지 않는다. */
#include <string.h>
#include "doc_snip.h"

/* doc:begin writer */
static kw_pipe_t log_pipe;
static uint8_t log_buf[16];                         /* the bytes on the way; any size
                                                     * 전달 중인 바이트를 담는다. 크기는 자유다. */

static void writer_main(void *arg)
{
    static const char *const text[] = { "boot ok;", "clock 48 MHz;", "ready;" };

    (void)arg;
    for (uint32_t i = 0; i < 3; i++)                /* waits in the second write: 8 + 13 bytes are more than 16
                                                     * 8 + 13바이트가 16바이트보다 많아 두 번째 쓰기에서 기다린다. */
        (void)kw_pipe_write(&log_pipe, text[i], strlen(text[i]), KW_FOREVER);
}
/* doc:end writer */

/* doc:begin reader */
/* kw_pipe_read() returns with what is there. Who needs a certain number of bytes reads until he has them.
 * kw_pipe_read()는 지금 있는 만큼만 반환한다. 필요한 바이트 수가 정해져 있으면 그만큼 모일 때까지 읽는다. */
static uint32_t read_all(kw_pipe_t *p, char *to, uint32_t len, uint32_t timeout)
{
    uint32_t got = 0;

    while (got < len) {
        int n = kw_pipe_read(p, to + got, len - got, timeout);

        if (n < 0)                                  /* KW_ETIMEOUT: nothing came for so long
                                                     * KW_ETIMEOUT이면 그 시간 동안 아무것도 오지 않았다. */
            break;
        got += (uint32_t)n;
    }
    return got;
}

static void reader(void)
{
    char part[10];
    uint32_t n;

    while ((n = read_all(&log_pipe, part, sizeof part, KW_MS(50))) != 0u)
        doc_print("%u: %.*s\n", n, (int)n, part);
}
/* doc:end reader */

/* doc:begin nowait */
static void from_interrupt(void *arg)               /* a handler never waits: it takes what fits and counts the rest
                                                     * 핸들러는 절대 대기하지 않는다. 들어가는 만큼 받고 나머지는 개수를 센다. */
{
    static const char burst[] = "0123456789abcdefghij";

    *(int *)arg = kw_pipe_write(&log_pipe, burst, sizeof burst - 1u, KW_NO_WAIT);
}
/* doc:end nowait */

static kw_thread_t writer;
static uint32_t writer_stack[256] __attribute__((aligned(8)));

void doc_main(void)
{
    int sent = 0;

    kw_pipe_init(&log_pipe, log_buf, sizeof log_buf);
    (void)kw_thread_create(&writer, "writer", writer_main, NULL, writer_stack, sizeof writer_stack, 2, KW_AFFINITY_ANY);
    reader();
    (void)kw_thread_join(&writer, KW_FOREVER);
    doc_interrupt(from_interrupt, &sent);
    doc_print("%d of 20 bytes fitted\n", sent);
}
