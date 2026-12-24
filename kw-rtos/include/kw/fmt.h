/* kw-rtos: formatted text without a C library, for applications and the shell.
 *
 *   kw_printf()                          to the console
 *   kw_serial_printf()                   to a serial device
 *   kw_snprintf()                        into a buffer
 *   kw_vprint()                          to a place of the caller's own
 *   kw_vfmt()                            the formatter below them
 *
 * kw_vfmt() lists the conversions; no floating point. No heap and no static buffer: what a call needs is on the caller's
 * stack. Component fmt has the last three lines and needs neither kernel nor chip; component print has the first two and
 * needs fmt and a serial device in the image. */
#ifndef KW_FMT_H
#define KW_FMT_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_device;

/* Behind a prototype: the compiler checks the arguments against the format, which is parameter `fmt`, the first argument
 * being parameter `args`, both counted from 1. On Arm uint32_t is unsigned long: write "%lu", or PRIu32 of <inttypes.h>. */
#define KW_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))

/* ---- the formatter --------------------------------------------------------------------------------- */
/* Where the text goes. The caller sets every field and may use the structure again. */
struct kw_fmt_out {
    char *buf;              /* characters go to buf[len++]; not read or written when cap is 0 */
    uint16_t len;           /* characters in buf: usually 0 before the call, the ones that are stored after it */
    uint16_t cap;           /* bytes at buf, 0..65535. No NUL is written: whoever wants one keeps a byte back for it */
    /* Empties buf: hands buf[0..len-1] on and sets len to 0. Called when a character does not fit any more and once at
     * the end, there also with len 0. Runs in the context of kw_vfmt(). The result is not looked at: an error is kept
     * behind ctx. NULL: characters beyond cap are counted and not stored, as snprintf() needs it; the same happens
     * when a call leaves buf full. */
    int (*flush)(struct kw_fmt_out *o);
    void *ctx;              /* for flush() */
};

/* Format text.
 *   o      where it goes
 *   fmt    text with conversions: % [flags] [width] [.precision] [length] conversion
 *   ap     the arguments; its value is indeterminate afterwards, the caller still calls va_end()
 * Conversions: %d %i (int), %u %x %X (unsigned), %c, %s (NULL prints "(null)"), %p (always 8 hexadecimal digits, flags
 * and width are ignored), %%. Flags: '-' left-aligned, '0' numbers filled with zeros after the sign. Width: the least
 * number of characters. Precision: for %s the most characters that are taken, and nothing behind them is read, so the
 * string needs no NUL then; the other conversions ignore it. Both are digits or '*', an int argument; a negative width
 * means '-', a negative precision none.
 * Lengths: l, z, h and hh are accepted and mean 32 bits; ll means 64 bits with KW_CFG_FMT_LL=1 and is not known without
 * it. No floating point.
 * At a conversion it does not know, the rest of fmt from its '%' on is copied as it is and no further argument is read.
 * Returns the number of characters of the whole text, stored or not.
 * Any context in which flush() may be called; no lock, no static data. Stack on Arm: about 100 bytes, 170 with
 * KW_CFG_FMT_LL=1, plus flush(). */
int kw_vfmt(struct kw_fmt_out *o, const char *fmt, va_list ap);

/* ---- into a buffer --------------------------------------------------------------------------------- */
/* snprintf() of C on kw_vfmt(): at most size - 1 characters and a NUL. size 0 writes nothing, and buf may be NULL then.
 *   buf, size   the buffer and its bytes; more than 65536 count as 65536
 *   fmt, ap     as for kw_vfmt()
 * Returns the length of the whole text: it was cut when the result is >= size. Any context. Stack on Cortex-M3: 152 bytes. */
int kw_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
/* kw_vsnprintf() with the arguments behind the format. */
int kw_snprintf(char *buf, size_t size, const char *fmt, ...) KW_PRINTF(3, 4);

/* ---- to a place of the caller's own ---------------------------------------------------------------- */
/* Where kw_vprint() puts text.
 *   ctx   from the caller of kw_vprint()
 *   buf   `len` characters, 1 to 32, valid during the call only; no NUL
 * A result < 0 ends the output. Runs in the context of kw_vprint(). */
typedef int (*kw_print_fn)(void *ctx, const char *buf, uint32_t len);

/* Formats, and hands the text to put(ctx, ...) in pieces of at most 32 characters: for a file, or for a protocol that wants
 * '\n' unchanged.
 *   fmt, ap   as for kw_vfmt()
 * Returns the length of the whole text, or the first negative result of put(); no piece follows it. Context: that of
 * put(). Stack on Cortex-M3: 184 bytes and put(). */
int kw_vprint(kw_print_fn put, void *ctx, const char *fmt, va_list ap);

/* ---- to a serial device ---------------------------------------------------------------------------- */
/* Formatted text to a serial device; every '\n' leaves as CR LF.
 *   dev   a serial device, not NULL
 * Blocks as kw_serial_write() does: a thread waits while the transmit ring is full. A caller that cannot wait (handler, boot,
 * interrupts masked) sends polled, loses nothing and takes no lock.
 * One call is one piece: threads that call these three functions or kw_serial_write_atomic() never mix their texts, because
 * one mutex for all ports is held for the whole call. A plain kw_serial_write() may fall in between. A program that is
 * unloaded meanwhile writes its piece to the end first; a thread that a fault ends in the call, for example because of a bad
 * pointer behind "%s", leaves a part of its piece at most, and the others go on.
 * Returns the length of the text (a CR is not counted), or the negative result of the write that failed: KW_ENODEV,
 * KW_ETIMEOUT. Any context except a fault handler. Stack on Cortex-M3: 248 bytes and kw_serial_write(); a
 * handler has them on the stack of KW_CFG_HANDLER_STACK_SIZE, of which one print call takes about 400 bytes. */
int kw_serial_vprintf(const struct kw_device *dev, const char *fmt, va_list ap);
/* kw_serial_vprintf() with the arguments behind the format. */
int kw_serial_printf(const struct kw_device *dev, const char *fmt, ...) KW_PRINTF(2, 3);
/* kw_serial_printf() to the console of the image, kw_console_dev(). On a board without one KW_ENODEV, and nothing is
 * formatted. */
int kw_printf(const char *fmt, ...) KW_PRINTF(1, 2);

#ifdef __cplusplus
}
#endif
#endif /* KW_FMT_H */
