/* doc/kernel/work.md: an interrupt handler leaves the long part to a thread; work with a delay.
 * doc/kernel/work.md의 예제다. 인터럽트 핸들러가 긴 작업을 스레드에 맡기는 방식과 지연 작업을 보여 준다. */
#include <stddef.h>
#include "doc_snip.h"
#include <kw/kw_work.h>

/* doc:begin work */
struct uart {
    kw_work_t rx_work;                              /* embedded: the handler finds the rest from here
                                                     * 내장된 멤버다. 핸들러가 여기서 나머지를 찾는다. */
    uint32_t bytes;
};
static struct uart uart0;
static kw_sem_t printed;

static void rx_handler(kw_work_t *w)                /* in the thread of the queue: may wait
                                                     * 큐의 스레드 안에서는 대기할 수 있다. */
{
    struct uart *u = (struct uart *)((char *)w - offsetof(struct uart, rx_work));

    doc_print("%u bytes\n", u->bytes);
    (void)kw_sem_give(&printed);
}

static void uart_isr(void *arg)                     /* interrupt handler: short / 인터럽트 핸들러는 짧게 끝낸다. */
{
    struct uart *u = arg;

    u->bytes += 16;
    (void)kw_work_submit(&kw_sys_workq, &u->rx_work);
}
/* doc:end work */

/* doc:begin delayed */
static kw_dwork_t led_off;

static void led_off_handler(kw_work_t *w) { (void)w; doc_print("led off\n"); (void)kw_sem_give(&printed); }

static void blink(void)
{
    kw_dwork_init(&led_off, led_off_handler);
    doc_print("led on\n");
    (void)kw_dwork_schedule(&kw_sys_workq, &led_off, KW_MS(20));    /* called again it starts the delay anew
         * 다시 호출하면 지연 시간을 처음부터 다시 센다. */
}
/* doc:end delayed */

void doc_main(void)
{
    /* doc:begin start */
    (void)kw_sys_workq_start();                     /* once, for the whole firmware / 펌웨어 전체에서 한 번만 한다. */
    kw_work_init(&uart0.rx_work, rx_handler);
    /* doc:end start */
    kw_sem_init(&printed, 0, 1);
    doc_interrupt(uart_isr, &uart0);
    (void)kw_sem_take(&printed, KW_FOREVER);
    blink();
    (void)kw_sem_take(&printed, KW_FOREVER);
}
