/* doc/kernel/actors.md: a state machine that owns its data and gets events. */
#include "doc_snip.h"
#include <kw/kw_fw.h>

/* doc:begin types */
enum { SIG_PRESS = KW_SIG_USER, SIG_TIMEOUT };      /* the signals of the application */

typedef struct {
    kw_actor_t super;                               /* first member */
    kw_tevent_t timer;
    uint32_t presses;                               /* only this actor touches it: no lock */
} lamp_t;

static int lamp_off(kw_actor_t *a, const kw_event_t *e);
static int lamp_on(kw_actor_t *a, const kw_event_t *e);
/* doc:end types */

static kw_sem_t dark;

/* doc:begin states */
static int lamp_off(kw_actor_t *a, const kw_event_t *e)
{
    lamp_t *me = (lamp_t *)a;

    switch (e->sig) {
    case SIG_PRESS:
        me->presses++;
        return KW_TRAN(a, lamp_on);                 /* leaves this state, enters the other one */
    default:
        return KW_IGNORED;
    }
}

static int lamp_on(kw_actor_t *a, const kw_event_t *e)
{
    lamp_t *me = (lamp_t *)a;

    switch (e->sig) {
    case KW_SIG_ENTRY:
        doc_print("on, press %u\n", me->presses);
        (void)kw_tevent_arm(&me->timer, KW_MS(20), 0);      /* SIG_TIMEOUT in 20 ms */
        return KW_HANDLED;
    case SIG_TIMEOUT:
        return KW_TRAN(a, lamp_off);
    case KW_SIG_EXIT:
        doc_print("off\n");
        (void)kw_sem_give(&dark);
        return KW_HANDLED;
    default:
        return KW_IGNORED;
    }
}
/* doc:end states */

static lamp_t lamp;
static uint32_t lamp_stack[256] __attribute__((aligned(8)));
static const kw_event_t *lamp_queue[4];

void doc_main(void)
{
    static const kw_event_t press = { SIG_PRESS, 0, 0 };    /* a static event: used again and again */

    kw_sem_init(&dark, 0, 1);
    /* doc:begin start */
    kw_fw_init();
    kw_tevent_init(&lamp.timer, &lamp.super, SIG_TIMEOUT);
    (void)kw_actor_start(&lamp.super, "lamp", 2, KW_AFFINITY_ANY, lamp_stack, sizeof lamp_stack,
                         lamp_queue, 4, lamp_off);
    (void)kw_actor_post(&lamp.super, &press);               /* also from an interrupt handler */
    /* doc:end start */
    (void)kw_sem_take(&dark, KW_FOREVER);
    (void)kw_actor_post(&lamp.super, &press);
    (void)kw_sem_take(&dark, KW_FOREVER);
}
