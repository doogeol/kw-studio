/* Registers of the console of scripts/kwemu (class Console in its devices.py). It is no hardware: every number here is a
 * convention between that file, this one and tests/target/test_host.h. */
#ifndef DRV_KW_EMU_CONSOLE_H
#define DRV_KW_EMU_CONSOLE_H

#include <kw/drivers/serial.h>
#include <kw/reg.h>

#define EMU_CONSOLE_DATA    0x00u           /* write: sends the low byte, there is always room */
#define EMU_CONSOLE_EXIT    0x04u           /* write: ends the run with this exit code */
#define EMU_CONSOLE_RXDATA  0x08u           /* read: takes the oldest received byte; 0 without one */
#define EMU_CONSOLE_STATUS  0x0Cu           /* read only */
#define EMU_CONSOLE_ST_RXNE     KW_BIT(0)   /* a received byte waits */
#define EMU_CONSOLE_ST_TXNF     KW_BIT(1)   /* always 1 */

struct kw_emu_console_data {
    struct kw_serial_port port;             /* first: the class core finds it at dev->data */
};

#endif /* DRV_KW_EMU_CONSOLE_H */
