/* Bytes that arrive before anybody wants them. Without a receive ring the port takes none until a callback is there: the
 * first byte of the input waits in the buffer of the UART by then, and its request has never been raised. The callback has to
 * get it and all the others behind it, and likewise when the receive interrupt goes off and on in between. QEMU gives the next byte when the buffer is empty. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/drivers/serial.h>

/* The runner reads these. */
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

#define UART_STATE (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x4u))    /* bit 1: a byte waits */
#define UART_CTRL  (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x8u))    /* bit 3: interrupt when one arrives */
#define UART_INT   (*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0xCu))    /* bit 1: its request */

static void on_byte(void *arg, uint8_t c, uint32_t status)
{
    (void)arg;
    if (got < sizeof(text))
        text[got] = c;
    got++;
    flags |= status;
    if (got == 3u) {                    /* the fourth byte finds the interrupt off, as rx_irq(dev, 0) leaves it */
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
