/* The part of <stdlib.h> that kw-rtos has.
 *
 * strtol(), strtoul() and atoi() are in lib/libc/stdlib.c. exit() and abort() are exports of the POSIX layer: a program that
 * does without it ends with kw_app_exit() of kw/app.h. malloc() and its
 * companions belong to the program that wants a heap: kw/heap_impl.h, included in one of its sources, defines them. */
#ifndef KW_LIBC_STDLIB_H
#define KW_LIBC_STDLIB_H

#include <stddef.h>

#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1

/* End the calling program with that exit code: kw_posix_exit() of kw/posix.h. abort() is exit(134). Both exist with the POSIX
 * layer only. No return. Threads only. */
void exit(int code) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));

/* The number at the start of the string s, behind blanks and an optional sign.
 *   end   if not NULL, *end = the first character that was not used; s itself if there was no digit
 *   base  2..36, or 0: 16 behind "0x", 8 behind "0", else 10. "0x" is also skipped for base 16
 * 0 without a digit or with another base. A value that does not fit gives LONG_MAX or LONG_MIN, from strtoul() ULONG_MAX.
 * errno is NOT set. strtoul() takes a minus sign, too: the result is then ULONG_MAX + 1 - value. Any context. */
long          strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);

/* (int)strtol(s, NULL, 10). Any context. */
int atoi(const char *s);

/* The heap of a program, see kw/heap_impl.h. The firmware exports none of these. Not from two threads at once, unless the
 * program defines the lock that kw/heap_impl.h describes.
 * malloc(): n bytes at a multiple of 8, or NULL with errno ENOMEM. malloc(0) returns a block, too. */
void *malloc(size_t n);
/* Give a block back. NULL is ignored; any other value comes from one of the three others and is given back once. */
void  free(void *p);
/* n items of `size` bytes, all 0; NULL if n x size overflows or does not fit. */
void *calloc(size_t n, size_t size);
/* A block of n bytes with the first bytes of p, which is given back. p == NULL: malloc(n). NULL: nothing fits, and p is still
 * valid and unchanged. */
void *realloc(void *p, size_t n);

#endif /* KW_LIBC_STDLIB_H */
