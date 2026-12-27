/* Bytes that arrive before anybody wants them. Without a receive ring the port takes none until a callback is there: the
 * first byte of the input waits in the buffer of the UART by then, and its request has never been raised. The callback has to
 * get it and all the others behind it, and likewise when the receive interrupt goes off and on in between. QEMU gives the next byte when the buffer is empty. */
#include "../kernel/test_image.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/device.h>
#include <kw/drivers/serial.h>
#include "uart_input.h"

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

#ifdef KW_DT_USART1_REG_BASE            /* STM32F2: a request is a level */
#define UART_WAITS ((*(volatile uint32_t *)KW_DT_USART1_REG_BASE & 0x20u) != 0u)
static void uart_rx_off(void) { *(volatile uint32_t *)(KW_DT_USART1_REG_BASE + 0xCu) &= ~0x20u; }
#else                                   /* CMSDK: it is an event */
#define UART_WAITS ((*(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x4u) & 2u) != 0u)
static void uart_rx_off(void)
{
    *(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0x8u) &= ~8u;     /* interrupt when a byte arrives */
    *(volatile uint32_t *)(KW_DT_UART0_REG_BASE + 0xCu) = 2u;       /* its request */
}
#endif

static void on_byte(void *arg, uint8_t c, uint32_t status)
{
    (void)arg;
    if (got < sizeof(text))
        text[got] = c;
    got++;
    flags |= status;
    if (got == 3u)                      /* the fourth byte finds the interrupt off, as rx_irq(dev, 0) leaves it */
        uart_rx_off();
}

static void main_thread(void *arg)
{
    uint32_t i;

    (void)arg;
    (void)kw_thread_sleep(5);
    MUST(UART_WAITS && got == 0u);
    MUST(kw_serial_set_rx_callback(KW_DT_CONSOLE, on_byte, NULL) == KW_OK);
    (void)kw_thread_sleep(5);
    MUST(got == 3u && UART_WAITS);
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
    uart_input_wait();
    (void)kw_thread_create(&tmain, "main", main_thread, NULL, smain, sizeof(smain), 4, KW_AFFINITY_ANY);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
