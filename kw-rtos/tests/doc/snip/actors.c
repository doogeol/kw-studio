/* doc/kernel/actors.md: a state machine that owns its data and gets events.
 * doc/kernel/actors.md의 예제다. 상태 머신이 자체 데이터를 소유하고 이벤트를 받는다. */
#include "doc_snip.h"
#include <kw/kw_fw.h>

/* doc:begin types */
enum { SIG_PRESS = KW_SIG_USER, SIG_TIMEOUT };      /* the signals of the application / 앱이 쓰는 신호 */

typedef struct {
    kw_actor_t super;                               /* first member / 첫 번째 멤버 */
    kw_tevent_t timer;
    uint32_t presses;                               /* only this actor touches it: no lock
                                                     * 이 액터만 접근하므로 잠금이 필요 없다. */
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
        return KW_TRAN(a, lamp_on);                 /* leaves this state, enters the other one
                                                     * 현재 상태를 벗어나 다른 상태로 들어간다. */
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
        (void)kw_tevent_arm(&me->timer, KW_MS(20), 0);      /* SIG_TIMEOUT in 20 ms / 20 ms 뒤에 SIG_TIMEOUT 발생 */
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
    static const kw_event_t press = { SIG_PRESS, 0, 0 };    /* a static event: used again and again / 반복해서 쓰는 정적 이벤트 */

    kw_sem_init(&dark, 0, 1);
    /* doc:begin start */
    kw_fw_init();
    kw_tevent_init(&lamp.timer, &lamp.super, SIG_TIMEOUT);
    (void)kw_actor_start(&lamp.super, "lamp", 2, KW_AFFINITY_ANY, lamp_stack, sizeof lamp_stack,
                         lamp_queue, 4, lamp_off);
    (void)kw_actor_post(&lamp.super, &press);               /* also from an interrupt handler / 인터럽트 핸들러에서도 가능하다. */
    /* doc:end start */
    (void)kw_sem_take(&dark, KW_FOREVER);
    (void)kw_actor_post(&lamp.super, &press);
    (void)kw_sem_take(&dark, KW_FOREVER);
}
