/* <fcntl.h> for programs. Reference: kw/posix.h. There is no fcntl(). */
#ifndef KW_POSIX_FCNTL_H
#define KW_POSIX_FCNTL_H

#include "kw/posix_abi.h"

#define O_RDONLY    KW_O_RDONLY
#define O_WRONLY    KW_O_WRONLY
#define O_RDWR      KW_O_RDWR
#define O_ACCMODE   KW_O_ACCMODE
#define O_APPEND    KW_O_APPEND
#define O_CREAT     KW_O_CREAT
#define O_TRUNC     KW_O_TRUNC
#define O_EXCL      KW_O_EXCL

/* Open a file: kw_posix_open(). A device has no path. */
int open(const char *path, int flags, ...);

#endif /* KW_POSIX_FCNTL_H */
