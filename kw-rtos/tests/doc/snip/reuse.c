/* doc/kernel/data-passing.md: numbers of free slots on a stack, free buffers in a LIFO. */
#include "doc_snip.h"

/* doc:begin stack */
static kw_stack_t free_slots;
static uintptr_t free_slots_buf[3];                 /* room for every number there is: a push cannot fail */

static void slots(void)
{
    uintptr_t a, b, c;

    kw_stack_init(&free_slots, free_slots_buf, 3);
    for (uintptr_t i = 0; i < 3; i++)
        (void)kw_stack_push(&free_slots, i);        /* at the start all three are free */

    (void)kw_stack_pop(&free_slots, &a, KW_FOREVER);
    (void)kw_stack_pop(&free_slots, &b, KW_FOREVER);
    doc_print("slots %u and %u are mine\n", (uint32_t)a, (uint32_t)b);
    (void)kw_stack_push(&free_slots, a);            /* from any context, an interrupt handler too */
    (void)kw_stack_pop(&free_slots, &c, KW_FOREVER);
    doc_print("slot %u again\n", (uint32_t)c);      /* last in, first out */
}
/* doc:end stack */

/* doc:begin lifo */
struct buffer {
    void *link;                                     /* first word: belongs to the kernel while the buffer is free */
    uint32_t id;
    uint8_t data[56];
};
static kw_lifo_t free_buffers;
static struct buffer buffers[3];

static void lifo(void)
{
    struct buffer *b, *last;

    kw_lifo_init(&free_buffers);
    for (uint32_t i = 0; i < 3; i++) {
        buffers[i].id = i;
        kw_lifo_put(&free_buffers, &buffers[i]);
    }
    b = kw_lifo_get(&free_buffers, KW_FOREVER);     /* waits while no buffer is free */
    last = kw_lifo_get(&free_buffers, KW_FOREVER);
    doc_print("buffers %u and %u\n", b->id, last->id);
    kw_lifo_put(&free_buffers, b);                  /* given back: the next one to be used */
    b = kw_lifo_get(&free_buffers, KW_FOREVER);
    doc_print("buffer %u again\n", b->id);
}
/* doc:end lifo */

void doc_main(void)
{
    slots();
    lifo();
}
