/* <stdio.h> for programs. Reference: kw/posix.h; the conversions of printf() and their limits are in kw/fmt.h.
 *
 * Nothing is buffered. The streams are descriptors under another name: their functions are compiled into the program that
 * uses them and call open(), read(), write(), lseek() and close(). There is no ungetc(), feof() or ferror(): test results. */
#ifndef KW_POSIX_STDIO_H
#define KW_POSIX_STDIO_H

#include "kw/posix_abi.h"
#include <stdarg.h>
#include "fcntl.h"
#include "sys/types.h"
#include "unistd.h"

typedef struct kw_px_stream FILE;       /* never defined: a FILE * is a descriptor + 1 */

#define stdin   ((FILE *)1)
#define stdout  ((FILE *)2)
#define stderr  ((FILE *)3)
#define EOF     (-1)

/* Descriptor of a stream. */
#define fileno(f)               ((int)(intptr_t)(f) - 1)

/* ---- formatted and plain output, one character of input: the functions kw_posix_<name>() ---- */
int  printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int  vprintf(const char *fmt, va_list ap) __attribute__((format(printf, 1, 0)));
int  dprintf(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int  vdprintf(int fd, const char *fmt, va_list ap) __attribute__((format(printf, 2, 0)));
int  snprintf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int  vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) __attribute__((format(printf, 3, 0)));
int  puts(const char *s);
int  putchar(int c);
int  getchar(void);
void perror(const char *s);

/* Give a file or directory another path: kw_posix_rename(). */
int  rename(const char *from, const char *to);

/* snprintf() without a limit: buf must be large enough. */
#define sprintf(buf, ...)       snprintf(buf, 0x7FFFFFFF, __VA_ARGS__)

/* dprintf(), vdprintf() to a stream. fputs() returns the number of characters, or -1 (EOF). */
#define fprintf(f, ...)         dprintf(fileno(f), __VA_ARGS__)
#define vfprintf(f, fmt, ap)    vdprintf(fileno(f), fmt, ap)
#define fputs(s, f)             dprintf(fileno(f), "%s", s)

/* ---- streams. Context as for the descriptor calls: threads only ---- */
/* Does nothing, because nothing is buffered. 0. */
static inline int fflush(FILE *f)
{
    (void)f;
    return 0;
}

/* Open a file. mode: "r" for reading; "w" for writing, the file is created or emptied; "a" for writing at the end, the file
 * is created if it is missing. A "+" behind the letter opens it for reading and writing; "b" is ignored. NULL with the
 * errno of open(), EINVAL for another letter. */
static inline FILE *fopen(const char *path, const char *mode)
{
    int flags = mode[0] == 'r' ? O_RDONLY : mode[0] == 'w' ? O_WRONLY | O_CREAT | O_TRUNC :
                mode[0] == 'a' ? O_WRONLY | O_CREAT | O_APPEND : O_ACCMODE;         /* which open() refuses */

    if (flags != O_ACCMODE && (mode[1] == '+' || (mode[1] != 0 && mode[2] == '+')))
        flags = (flags & ~O_ACCMODE) | O_RDWR;
    return (FILE *)(intptr_t)(open(path, flags) + 1);
}

/* Close a stream. 0, or EOF with the errno of close(). */
static inline int fclose(FILE *f)
{
    return close(fileno(f));
}

/* Read up to n items of `size` bytes. Returns the number of whole items; 0 if size or n is 0, at the end, or on an error,
 * which errno tells. */
static inline size_t fread(void *p, size_t size, size_t n, FILE *f)
{
    ssize_t got = size != 0 && n != 0 ? read(fileno(f), p, size * n) : 0;

    return got > 0 ? (size_t)got / size : 0;
}

/* Write n items of `size` bytes. Returns the number of whole items written, as fread(). */
static inline size_t fwrite(const void *p, size_t size, size_t n, FILE *f)
{
    ssize_t put = size != 0 && n != 0 ? write(fileno(f), p, size * n) : 0;

    return put > 0 ? (size_t)put / size : 0;
}

/* Read one byte: 0..255, or EOF at the end or on an error. */
static inline int fgetc(FILE *f)
{
    unsigned char c;

    return read(fileno(f), &c, 1) == 1 ? c : EOF;
}

/* Write one byte, (unsigned char)c. Returns it, or EOF. */
static inline int fputc(int c, FILE *f)
{
    unsigned char byte = (unsigned char)c;

    return write(fileno(f), &byte, 1) == 1 ? byte : EOF;
}

/* Read a line: up to n - 1 bytes, the last of them the '\n' if it fits, and a NUL behind them. One call of read() per byte.
 * Returns buf, or NULL when nothing was read. From a terminal the Enter key arrives as '\n'. */
static inline char *fgets(char *buf, int n, FILE *f)
{
    int i = 0, c = 0;

    while (i < n - 1 && c != '\n' && (c = fgetc(f)) != EOF)
        buf[i++] = (char)c;
    if (n < 1 || (i == 0 && n > 1))
        return NULL;
    buf[i] = 0;
    return buf;
}

/* Set the position: lseek(). 0 or -1. */
static inline int fseek(FILE *f, long off, int whence)
{
    return lseek(fileno(f), off, whence) < 0 ? -1 : 0;
}

/* The position from the start of the file, or -1. */
static inline long ftell(FILE *f)
{
    return lseek(fileno(f), 0, SEEK_CUR);
}

#endif /* KW_POSIX_STDIO_H */
