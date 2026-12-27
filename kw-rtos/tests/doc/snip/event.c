/* doc/kernel/event.md: wait for several conditions at once; bits that belong to a thread.
 * doc/kernel/event.md의 예제다. 여러 조건을 동시에 기다리며 스레드에 속한 비트를 쓴다. */
#include "doc_snip.h"

/* doc:begin flags */
#define EV_LINK   0x1u
#define EV_CONFIG 0x2u
#define EV_STOP   0x4u
static kw_evt_t status;

static void link_up(void *arg) { (void)arg; (void)kw_evt_set(&status, EV_LINK); }       /* interrupt handler / 인터럽트 핸들러 */

static void wait_ready(void)
{
    uint32_t got;

    (void)kw_evt_set(&status, EV_CONFIG);
    doc_interrupt(link_up, NULL);
    (void)kw_evt_wait(&status, EV_LINK | EV_CONFIG, KW_EVT_ALL | KW_EVT_CLEAR, KW_FOREVER, &got);
    doc_print("both are set: %x\n", got);
    if (kw_evt_wait(&status, EV_LINK | EV_STOP, KW_EVT_ANY, KW_NO_WAIT, &got) == KW_EAGAIN)
        doc_print("KW_EVT_CLEAR has taken them\n");
}
/* doc:end flags */

/* doc:begin notify */
#define N_RX 0x1u
#define N_TX 0x2u
static kw_thread_t driver;
static uint32_t driver_stack[192] __attribute__((aligned(8)));

static void driver_main(void *arg)
{
    uint32_t bits, all = 0;

    (void)arg;
    while (all != (N_RX | N_TX)) {
        (void)kw_thread_notify_wait(N_RX | N_TX, KW_FOREVER, &bits);    /* any of them; they are cleared
             * 어느 하나라도 해당하면 된다. 비트는 지운다. */
        all |= bits;
    }
    doc_print("driver: rx and tx\n");
}

static void rx(void *arg) { (void)arg; (void)kw_thread_notify(&driver, N_RX); }         /* interrupt handler / 인터럽트 핸들러 */
/* doc:end notify */

void doc_main(void)
{
    kw_evt_init(&status);
    wait_ready();
    (void)kw_thread_create(&driver, "driver", driver_main, NULL, driver_stack, sizeof driver_stack, 2, KW_AFFINITY_ANY);
    doc_interrupt(rx, NULL);
    (void)kw_thread_notify(&driver, N_TX);
    (void)kw_thread_join(&driver, KW_FOREVER);
}
