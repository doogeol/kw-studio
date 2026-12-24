/* kw-rtos: text formatting without a C library, for the shell and for printf() of the POSIX layer. Component fmt; it
 * needs neither kernel nor chip. */
#ifndef KW_FMT_H
#define KW_FMT_H

#include <stdarg.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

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

#ifdef __cplusplus
}
#endif
#endif /* KW_FMT_H */
