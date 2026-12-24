/* <unistd.h> for programs. Reference: kw/posix.h */
#ifndef KW_POSIX_UNISTD_H
#define KW_POSIX_UNISTD_H

#include <kw/posix_abi.h>
#include "sys/types.h"

#define STDIN_FILENO    0
#define STDOUT_FILENO   1
#define STDERR_FILENO   2

#define SEEK_SET        KW_SEEK_SET
#define SEEK_CUR        KW_SEEK_CUR
#define SEEK_END        KW_SEEK_END

/* Files: the functions kw_posix_<name>(). */
int      close(int fd);
ssize_t  read(int fd, void *buf, size_t len);
ssize_t  write(int fd, const void *buf, size_t len);
off_t    lseek(int fd, off_t off, int whence);
int      fsync(int fd);
int      isatty(int fd);
int      unlink(const char *path);
int      rmdir(const char *path);

/* Sleep at least that long: kw_posix_sleep(), kw_posix_usleep(). */
unsigned sleep(unsigned seconds);
int      usleep(useconds_t us);

/* The process: kw_posix_getpid(); _exit() is the same as exit(), because no output waits in a buffer. */
pid_t    getpid(void);
void     _exit(int code) __attribute__((noreturn));

#endif /* KW_POSIX_UNISTD_H */
