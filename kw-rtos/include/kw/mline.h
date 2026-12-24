/* kw-rtos machine lines: `$K<type>,<field>,...*<check>` and a line feed, text that a program on the other side of a console
 * finds and checks, whatever stands around it (scripts/kwcli/mline.py is that side). Component mline; needs crc.
 *
 *     struct kw_mline m;
 *     kw_mline_begin(&m, 'V');
 *     kw_mline_hex(&m, version);
 *     n = kw_mline_end(&m);                   then send m.buf, n bytes, in one piece
 *
 * All functions: any context, no lock, no global state. The caller owns the storage. */
#ifndef KW_MLINE_H
#define KW_MLINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The longest line, with its line feed and NUL. */
#define KW_MLINE_MAX 128u

/* A line that is being built: 130 bytes, on the stack of the caller or static. */
struct kw_mline {
    uint8_t len;                /* characters in buf so far */
    uint8_t cut;                /* 1: a field did not fit, the line is incomplete; a cut string ends with "~ */
    char    buf[KW_MLINE_MAX];
};

/* Starts a line; what `m` held is gone. type: one letter A..Z that says what the fields mean. */
void kw_mline_begin(struct kw_mline *m, char type);
/* Appends a comma and `value` as lower-case hex without leading zeros; 0 is "0". */
void kw_mline_hex(struct kw_mline *m, uint32_t value);
/* Appends a comma and a word as it is. word: letters, digits, '.', '-' and '_' only, which is not checked. */
void kw_mline_word(struct kw_mline *m, const char *word);
/* Appends a comma and a string in quotes: at most `max` characters of `s`, or up to its NUL. A byte below 0x20 or above
 * 0x7E, a quote and a backslash become \xx, two hex digits. What does not fit is left out, and the field then ends with "~
 * instead of a quote alone. It must be the last field. */
void kw_mline_str(struct kw_mline *m, const char *s, uint32_t max);
/* Ends the line: a star, the low 16 bits of kw_crc32() over the characters behind the $ as four hex digits, a line feed and
 * a NUL; there is always room for them. Returns the number of characters before the NUL, at most KW_MLINE_MAX - 1. */
uint32_t kw_mline_end(struct kw_mline *m);

#ifdef __cplusplus
}
#endif

#endif /* KW_MLINE_H */
