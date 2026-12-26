/* A shell (kw/kw_shell.h) that talks over a serial device.
 *
 *     kw_shell_serial_io(&io, KW_DT_CONSOLE);
 *     kw_shell_init(&sh, &io);
 *     kw_shell_start(&sh, stack, sizeof stack, prio);
 *
 * Compiled in with class "serial" and KW_CFG_SHELL. */
#ifndef KW_SERIAL_SHELL_H
#define KW_SERIAL_SHELL_H

#include <kw/device.h>
#include <kw/kw_shell.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_DRIVER_MODEL && KW_CFG_SHELL
/* Fills `io` with functions that read and write `dev`, a device of class "serial".
 *   getc   one byte of kw_serial_read() with the time-out of the shell. A time-out is reported at once. Any other failure,
 *          such as KW_ENODEV of a suspended port, only after a sleep of 100 ms: the shell asks again immediately and would
 *          otherwise spin at its priority, for example against the thread that is suspending the system.
 *   putc   kw_serial_write_atomic(): the character does not fall into a line that another thread writes with that call.
 *   write  the same call for a whole line, where a stream has this member (KW_SHELL_WRITE).
 *   read   as getc, but all bytes that wait, where a stream has this member (KW_CFG_UPDATE_SHELL).
 * KW_OK, also for a port that is not ready. Thread or boot. */
int kw_shell_serial_io(kw_shell_io_t *io, const struct kw_device *dev);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_SERIAL_SHELL_H */
