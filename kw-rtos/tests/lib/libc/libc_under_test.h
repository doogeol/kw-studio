/* The functions of lib/libc and of kw/heap_impl.h under other names: the test compares them with those of the host. */
#ifndef LIBC_UNDER_TEST_H
#define LIBC_UNDER_TEST_H

#include <stddef.h>

#define KWL_HEAP_BYTES 512

size_t kwl_strlen(const char *s);
size_t kwl_strnlen(const char *s, size_t n);
char *kwl_strchr(const char *s, int c);
char *kwl_strrchr(const char *s, int c);
char *kwl_strcpy(char *d, const char *s);
char *kwl_strncpy(char *d, const char *s, size_t n);
void *kwl_memchr(const void *s, int c, size_t n);
long kwl_strtol(const char *s, char **end, int base);
unsigned long kwl_strtoul(const char *s, char **end, int base);
int kwl_atoi(const char *s);
void *kwl_malloc(size_t n);
void kwl_free(void *p);
void *kwl_calloc(size_t n, size_t size);
void *kwl_realloc(void *p, size_t n);
int *kwl_errno(void);                   /* errno of the heap functions */
extern int kwl_locked, kwl_lock_calls;  /* KW_HEAP_LOCK() without KW_HEAP_UNLOCK(); calls of the first */
extern const char *const kwl_heap;      /* first byte of the array */

#endif /* LIBC_UNDER_TEST_H */
