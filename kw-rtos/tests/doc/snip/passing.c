/* doc/kernel/data-passing.md: pointers through a FIFO, bytes through a ring and a pipe, a message to a named thread.
 * doc/kernel/data-passing.md의 예제다. FIFO로 포인터를, 링과 파이프로 바이트를, 이름을 지정한 스레드에 메시지를 보낸다. */
#include <string.h>
#include "doc_snip.h"

/* doc:begin fifo */
struct packet {
    void *link;                                     /* first word: belongs to the kernel while the item is queued
                                                     * 항목이 큐에 있는 동안 첫 워드는 커널이 소유한다. */
    uint32_t len;
};
static kw_fifo_t packets;

static void fifo(void)
{
    static struct packet a = { .len = 60 }, b = { .len = 1514 };
    struct packet *p;

    kw_fifo_init(&packets);
    kw_fifo_put(&packets, &a);                      /* the pointer only: nothing is copied, never full
                                                     * 포인터만 넘긴다. 복사하지 않으며 가득 차지 않는다. */
    kw_fifo_put(&packets, &b);
    while ((p = kw_fifo_get(&packets, KW_NO_WAIT)) != NULL)
        doc_print("packet of %u bytes\n", p->len);
}
/* doc:end fifo */

/* doc:begin ring */
static kw_ring_t rx;
static uint8_t rx_buf[8];                           /* a power of two / 2의 거듭제곱 */

static void received(void *arg)                     /* interrupt handler: the one producer / 인터럽트 핸들러가 유일한 생산자다. */
{
    (void)kw_ring_put(&rx, arg, 6);
}

static void ring(void)
{
    const uint8_t *p;
    uint32_t n;

    (void)kw_ring_init(&rx, rx_buf, sizeof rx_buf);
    for (int i = 0; i < 2; i++) {
        doc_interrupt(received, (void *)(uintptr_t)"abcdef");
        while ((p = kw_ring_span(&rx, &n), n) != 0u) {      /* bytes in place, up to the end of the buffer
                                                             * 버퍼 끝까지 해당 위치에서 바이트를 직접 다룬다. */
            doc_print("%.*s\n", (int)n, (const char *)p);
            (void)kw_ring_skip(&rx, n);             /* now the producer may use them again / 이제 생산자가 다시 쓸 수 있다. */
        }
    }
}
/* doc:end ring */

/* doc:begin mbox */
static kw_mbox_t box;
static kw_thread_t server;
static uint32_t server_stack[256] __attribute__((aligned(8)));

static void server_main(void *arg)
{
    char text[8];
    kw_mbox_msg_t m = { .data = text, .size = sizeof text };        /* from any thread, at most 8 bytes
         * 어느 스레드에서든 최대 8바이트 */

    (void)arg;
    if (kw_mbox_get(&box, &m, KW_FOREVER) == KW_OK)
        doc_print("server: %u bytes, info %u\n", m.size, m.info);
}

static void mbox(void)
{
    kw_mbox_msg_t m = { .data = (void *)(uintptr_t)"a longer text", .size = 13, .info = 7, .peer = &server };

    kw_mbox_init(&box);
    (void)kw_thread_create(&server, "server", server_main, NULL, server_stack, sizeof server_stack, 2, KW_AFFINITY_ANY);
    (void)kw_mbox_put(&box, &m, KW_FOREVER);        /* returns when the server has taken it / 서버가 받으면 반환한다. */
    (void)kw_thread_join(&server, KW_FOREVER);
    doc_print("client: %u of 13 bytes were taken\n", m.size);
}
/* doc:end mbox */

void doc_main(void)
{
    fifo();
    ring();
    mbox();
}
