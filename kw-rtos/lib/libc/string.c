/* The string routines of kw-rtos: byte loops, written for size (kw-rtos copies little, and seldom). */
#include <string.h>

/* No restrict: memmove() uses it on regions that overlap. */
static void copy_up(unsigned char *d, const unsigned char *s, size_t n)
{
    while (n--)
        *d++ = *s++;
}

void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    copy_up(d, s, n);
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;

    if (p <= q)
        copy_up(p, q, n);
    else
        while (n--)
            p[n] = q[n];
    return d;
}

void *memset(void *d, int c, size_t n)
{
    unsigned char *p = d;

    while (n--)
        *p++ = (unsigned char)c;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = a, *q = b;

    for (; n; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;

    for (; n; n--, p++)
        if (*p == (unsigned char)c)
            return (void *)(size_t)p;
    return NULL;
}

size_t strlen(const char *s)
{
    const char *p = s;

    while (*p)
        p++;
    return (size_t)(p - s);
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        unsigned char x = (unsigned char)*a, y = (unsigned char)*b;

        if (x != y || !x)
            return x - y;
    }
    return 0;
}

int strcmp(const char *a, const char *b)
{
    return strncmp(a, b, (size_t)-1);
}

char *strcpy(char *restrict d, const char *restrict s)
{
    char *p = d;

    while ((*p++ = *s++) != 0) { }
    return d;
}

char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    char *p = d;

    for (; n && *s; n--)
        *p++ = *s++;
    while (n--)
        *p++ = 0;
    return d;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)(size_t)s;
        if (!*s)
            return NULL;
    }
}

/* Length of the start of s in which strchr(set, character) finds something exactly when want is 1. */
static size_t span(const char *s, const char *set, int want)
{
    const char *p = s;

    for (; *p; p++)
        if ((strchr(set, *p) != NULL) != want)
            break;
    return (size_t)(p - s);
}

size_t strspn(const char *s, const char *set)
{
    return span(s, set, 1);
}

size_t strcspn(const char *s, const char *set)
{
    return span(s, set, 0);
}
