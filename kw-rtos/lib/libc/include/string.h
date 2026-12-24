/* The part of <string.h> that lib/libc/string.c implements, with the meaning the C standard gives it.
 *
 * Every function may be called from any context: threads, interrupts, start code before .data and .bss
 * are set up. None blocks, keeps state or checks its arguments, and the time grows with the length. Nothing needs
 * to be aligned. memcpy(), memmove() and memset() move words where they can: two regions at the same place inside
 * a word, best both at a multiple of 4, are copied three to four times as fast. In which order and how wide they
 * access the memory is not defined, so they are not for device registers. */
#ifndef KW_LIBC_STRING_H
#define KW_LIBC_STRING_H

#include <stddef.h>

/* Copy n bytes from s to d. The regions must not overlap. Returns d. */
void  *memcpy(void *restrict d, const void *restrict s, size_t n);

/* Copy n bytes from s to d; the regions may overlap. Returns d. */
void  *memmove(void *d, const void *s, size_t n);

/* Set n bytes at d to the low 8 bits of c. Returns d. */
void  *memset(void *d, int c, size_t n);

/* Compare n bytes as unsigned values. Returns a value below, equal to or above 0, as a is below, equal to
 * or above b. The time tells where the first difference is: not for comparing secrets. */
int    memcmp(const void *a, const void *b, size_t n);

/* First byte with the value (unsigned char)c in the n bytes at s, or NULL. */
void  *memchr(const void *s, int c, size_t n);

/* Length of the string s without its terminating 0. */
size_t strlen(const char *s);

/* The same, but at most n: s needs no terminating 0 within its first n characters. */
size_t strnlen(const char *s, size_t n);

/* Compare two strings as unsigned bytes. Returns a value below, equal to or above 0. */
int    strcmp(const char *a, const char *b);

/* The same for at most the first n characters. */
int    strncmp(const char *a, const char *b, size_t n);

/* Copy the string s with its terminating 0 to d, which must be large enough. Returns d. */
char  *strcpy(char *restrict d, const char *restrict s);

/* Copy at most n characters of s to d and fill the rest of the n bytes with 0. Without a 0 in the first n
 * characters of s the result has NO terminating 0. Returns d. */
char  *strncpy(char *restrict d, const char *restrict s, size_t n);

/* First character (char)c in the string s, or NULL. For c = 0 the address of the terminating 0. */
char  *strchr(const char *s, int c);

/* Last character (char)c in the string s, or NULL. For c = 0 the address of the terminating 0. */
char  *strrchr(const char *s, int c);

/* Length of the longest start of s that holds only characters of the string set. This one and strcspn() are for the firmware:
 * no module can import them. */
size_t strspn(const char *s, const char *set);

/* Length of the longest start of s that holds no character of the string set. */
size_t strcspn(const char *s, const char *set);

#endif /* KW_LIBC_STRING_H */
