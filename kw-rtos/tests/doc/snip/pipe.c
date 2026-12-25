/* doc/kernel/data-passing.md: a stream of bytes through a pipe; the borders of the writes are not kept. */
#include <string.h>
#include "doc_snip.h"

/* doc:begin writer */
static kw_pipe_t log_pipe;
static uint8_t log_buf[16];                         /* the bytes on the way; any size */

static void writer_main(void *arg)
{
    static const char *const text[] = { "boot ok;", "clock 48 MHz;", "ready;" };

    (void)arg;
    for (uint32_t i = 0; i < 3; i++)                /* waits in the second write: 8 + 13 bytes are more than 16 */
        (void)kw_pipe_write(&log_pipe, text[i], strlen(text[i]), KW_FOREVER);
}
/* doc:end writer */

/* doc:begin reader */
/* kw_pipe_read() returns with what is there. Who needs a certain number of bytes reads until he has them. */
static uint32_t read_all(kw_pipe_t *p, char *to, uint32_t len, uint32_t timeout)
{
    uint32_t got = 0;

    while (got < len) {
        int n = kw_pipe_read(p, to + got, len - got, timeout);

        if (n < 0)                                  /* KW_ETIMEOUT: nothing came for so long */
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
static void from_interrupt(void *arg)               /* a handler never waits: it takes what fits and counts the rest */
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
