/* Bytes that arrive before anybody wants them. Without a receive ring the port takes none until a callback is there: the
 * first byte of the input waits in the buffer of the UART by then, and its request has never been raised. The callback has to
 * get it and all the others behind it, and likewise when the receive interrupt goes off and on in between. QEMU gives the next byte when the buffer is empty.
 * 요청하기 전에 도착한 바이트를 시험한다. 수신 링이 없으면 포트는 콜백이 생길 때까지 아무것도 받지 않는다. 이때 첫 입력
 * 바이트는 UART 버퍼에 대기하고 요청은 한 번도 발생하지 않았다. 콜백은 이 바이트와 그 뒤의 모든 바이트를 받아야 한다. 도중에
 * 수신 인터럽트를 껐다 켜도 같다. QEMU는 버퍼가 비면 다음 바이트를 준다. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/drivers/serial.h>

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, got;

static uint8_t text[8];
static volatile uint32_t flags;
static kw_thread_t tmain;
static uint32_t smain[256];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

#define UART_STATE (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x4u))    /* bit 1: a byte waits
     * 비트 1이면 대기 중인 바이트가 있다 */
#define UART_CTRL  (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x8u))    /* bit 3: interrupt when one arrives
     * 비트 3은 바이트 도착 시 인터럽트다 */
#define UART_INT   (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0xCu))    /* bit 1: its request / 비트 1은 해당 요청이다 */

static void on_byte(void *arg, uint8_t c, uint32_t status)
{
    (void)arg;
    if (got < sizeof(text))
        text[got] = c;
    got++;
    flags |= status;
    if (got == 3u) {                    /* the fourth byte finds the interrupt off, as rx_irq(dev, 0) leaves it
                                         * 네 번째 바이트가 도착할 때는 rx_irq(dev, 0)이 인터럽트를 꺼 둔 상태다 */
        UART_CTRL &= ~8u;
        UART_INT = 2u;
    }
}

static void main_thread(void *arg)
{
    uint32_t i;

    (void)arg;
    (void)kw_thread_sleep(5);
    MUST((UART_STATE & 2u) != 0u && got == 0u);
    MUST(kw_serial_set_rx_callback(KW_DT_CONSOLE, on_byte, NULL) == KW_OK);
    (void)kw_thread_sleep(5);
    MUST(got == 3u && (UART_STATE & 2u) != 0u);
    MUST(kw_serial_set_rx_callback(KW_DT_CONSOLE, on_byte, NULL) == KW_OK);
    (void)kw_thread_sleep(5);
    MUST(got == 6u && flags == 0u && kw_irq_spurious == 0u);
    for (i = 0; i < 6u; i++)
        MUST(text[i] == 'a' + i);
    finish(0);
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0 && kw_dev_is_ready(KW_DT_CONSOLE));
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
