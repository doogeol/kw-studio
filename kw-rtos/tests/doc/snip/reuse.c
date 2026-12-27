/* doc/kernel/data-passing.md: numbers of free slots on a stack, free buffers in a LIFO.
 * doc/kernel/data-passing.md의 예제다. 빈 slot 번호는 스택에, 빈 버퍼는 LIFO에 둔다. */
#include "doc_snip.h"

/* doc:begin stack */
static kw_stack_t free_slots;
static uintptr_t free_slots_buf[3];                 /* room for every number there is: a push cannot fail
                                                     * 모든 번호를 넣을 공간이 있어 push가 실패할 수 없다. */

static void slots(void)
{
    uintptr_t a, b, c;

    kw_stack_init(&free_slots, free_slots_buf, 3);
    for (uintptr_t i = 0; i < 3; i++)
        (void)kw_stack_push(&free_slots, i);        /* at the start all three are free / 처음에는 세 개가 모두 비어 있다. */

    (void)kw_stack_pop(&free_slots, &a, KW_FOREVER);
    (void)kw_stack_pop(&free_slots, &b, KW_FOREVER);
    doc_print("slots %u and %u are mine\n", (uint32_t)a, (uint32_t)b);
    (void)kw_stack_push(&free_slots, a);            /* from any context, an interrupt handler too
                                                     * 인터럽트 핸들러를 포함한 모든 문맥에서 가능하다. */
    (void)kw_stack_pop(&free_slots, &c, KW_FOREVER);
    doc_print("slot %u again\n", (uint32_t)c);      /* last in, first out / 나중에 넣은 것을 먼저 꺼낸다. */
}
/* doc:end stack */

/* doc:begin lifo */
struct buffer {
    void *link;                                     /* first word: belongs to the kernel while the buffer is free
                                                     * 버퍼가 비어 있는 동안 첫 워드는 커널이 소유한다. */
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
    b = kw_lifo_get(&free_buffers, KW_FOREVER);     /* waits while no buffer is free / 빈 버퍼가 없으면 기다린다. */
    last = kw_lifo_get(&free_buffers, KW_FOREVER);
    doc_print("buffers %u and %u\n", b->id, last->id);
    kw_lifo_put(&free_buffers, b);                  /* given back: the next one to be used
                                                     * 반납한 버퍼를 다음에 가장 먼저 쓴다. */
    b = kw_lifo_get(&free_buffers, KW_FOREVER);
    doc_print("buffer %u again\n", b->id);
}
/* doc:end lifo */

void doc_main(void)
{
    slots();
    lifo();
}
