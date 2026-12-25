/* doc/kernel/msgq.md: items by copy; a full queue holds the sender back. */
#include "doc_snip.h"

/* doc:begin objects */
struct sample {
    uint16_t channel, value;
};
static kw_msgq_t samples;
static struct sample samples_buf[2];                /* room for two items; the queue copies them in and out */
/* doc:end objects */

static kw_thread_t source;
static uint32_t source_stack[192] __attribute__((aligned(8)));

/* doc:begin send */
static void source_main(void *arg)
{
    (void)arg;
    for (uint16_t i = 0; i < 4; i++) {
        struct sample s = { i, (uint16_t)(100u * i) };

        (void)kw_msgq_send(&samples, &s, KW_FOREVER);       /* the third call waits until there is room */
    }
}
/* doc:end send */

void doc_main(void)
{
    struct sample s;

    /* doc:begin init */
    kw_msgq_init(&samples, samples_buf, sizeof samples_buf[0], 2);
    /* doc:end init */
    (void)kw_thread_create(&source, "source", source_main, NULL, source_stack, sizeof source_stack, 2, KW_AFFINITY_ANY);
    while (kw_thread_state(&source) != KW_THREAD_BLOCKED)
        (void)kw_thread_sleep(1);
    doc_print("%u items, the source waits\n", kw_msgq_count(&samples));

    /* doc:begin receive */
    while (kw_msgq_recv(&samples, &s, KW_MS(50)) == KW_OK)
        doc_print("channel %u: %u\n", s.channel, s.value);
    doc_print("nothing for 50 ms\n");
    /* doc:end receive */
    (void)kw_thread_join(&source, KW_FOREVER);
}
