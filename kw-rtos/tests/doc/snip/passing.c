/* doc/kernel/data-passing.md: pointers through a FIFO, bytes through a ring and a pipe, a message to a named thread. */
#include <string.h>
#include "doc_snip.h"

/* doc:begin fifo */
struct packet {
    void *link;                                     /* first word: belongs to the kernel while the item is queued */
    uint32_t len;
};
static kw_fifo_t packets;

static void fifo(void)
{
    static struct packet a = { .len = 60 }, b = { .len = 1514 };
    struct packet *p;

    kw_fifo_init(&packets);
    kw_fifo_put(&packets, &a);                      /* the pointer only: nothing is copied, never full */
    kw_fifo_put(&packets, &b);
    while ((p = kw_fifo_get(&packets, KW_NO_WAIT)) != NULL)
        doc_print("packet of %u bytes\n", p->len);
}
/* doc:end fifo */

/* doc:begin ring */
static kw_ring_t rx;
static uint8_t rx_buf[8];                           /* a power of two */

static void received(void *arg)                     /* interrupt handler: the one producer */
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
        while ((p = kw_ring_span(&rx, &n), n) != 0u) {      /* bytes in place, up to the end of the buffer */
            doc_print("%.*s\n", (int)n, (const char *)p);
            (void)kw_ring_skip(&rx, n);             /* now the producer may use them again */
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
    kw_mbox_msg_t m = { .data = text, .size = sizeof text };        /* from any thread, at most 8 bytes */

    (void)arg;
    if (kw_mbox_get(&box, &m, KW_FOREVER) == KW_OK)
        doc_print("server: %u bytes, info %u\n", m.size, m.info);
}

static void mbox(void)
{
    kw_mbox_msg_t m = { .data = (void *)(uintptr_t)"a longer text", .size = 13, .info = 7, .peer = &server };

    kw_mbox_init(&box);
    (void)kw_thread_create(&server, "server", server_main, NULL, server_stack, sizeof server_stack, 2, KW_AFFINITY_ANY);
    (void)kw_mbox_put(&box, &m, KW_FOREVER);        /* returns when the server has taken it */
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
