/* The console: output on the serial device that /chosen/stdout-path of the board names (KW_DT_CONSOLE).
 *
 * All output here is polled: it works before the kernel runs, in a handler and with interrupts masked. The driver core
 * brings the port up in kw_dev_init(0), before the scheduler starts; until then, after a failed probe and while the port
 * is suspended, output is dropped. Bytes go out as they are: '\n' stays '\n'. Input: kw_serial_read(KW_DT_CONSOLE, ...).
 *
 * On a board without a console, and in a firmware without the driver model, every call is an empty inline function.
 *
 * For code of the firmware only: a module does not have the devicetree of the firmware. It writes with kw_serial_write() on
 * a device from kw_dev_find(). */
#ifndef KW_CONSOLE_H
#define KW_CONSOLE_H

#include "devicetree_generated.h"   /* first: KW_DT_CONSOLE decides which half of this header the source gets */
#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_DRIVER_MODEL && defined(KW_DT_CONSOLE)
#include <kw/drivers/serial.h>

/* Sends one byte; returns when it is in the transmit FIFO. A byte for which the FIFO has no room for 20 ms (flow control, a
 * dead line) is dropped. Any context except a fault handler. */
void kw_console_putc(char c);
/* Sends `len` bytes; what the FIFO does not take within 20 ms ends the call. Any context except a fault handler. */
static inline void kw_console_write(const char *buf, uint32_t len)
{
    (void)kw_serial_write_polled(KW_DT_CONSOLE, buf, len);
}
/* Sends a string without its NUL. As kw_console_write(). */
void kw_console_puts(const char *s);

/* Output function for a fault handler: kw_fault_print(info, kw_console_fault_putc, NULL). It takes no lock, because the
 * faulted code may hold it, and does nothing while the console is not ready. The first call switches the transmit interrupt
 * of the console off; from then on the interrupt handler leaves the transmit ring alone and every other output is polled,
 * until kw_console_fault_end(). Output of other cores may fall between the characters. ctx: ignored. Fault handler only. */
void kw_console_fault_putc(void *ctx, char c);
/* Ends what kw_console_fault_putc() began, for a fault that the system survives (KW_FAULT_KILL_THREAD): the transmit ring
 * is used again, and what it still holds goes out with the next write or flush. Without this call output stays polled.
 * Takes no lock, touches no hardware. Fault handler, before kw_fault_hook() returns, or thread. */
void kw_console_fault_end(void);

#else
static inline void kw_console_putc(char c) { (void)c; }
static inline void kw_console_write(const char *buf, uint32_t len) { (void)buf; (void)len; }
static inline void kw_console_puts(const char *s) { (void)s; }
static inline void kw_console_fault_putc(void *ctx, char c) { (void)ctx; (void)c; }
static inline void kw_console_fault_end(void) { }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_CONSOLE_H */
