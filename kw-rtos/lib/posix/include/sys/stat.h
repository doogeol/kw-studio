/* <sys/stat.h> for programs. Reference: kw/posix.h; struct stat is struct kw_stat of kw/posix_abi.h */
#ifndef KW_POSIX_SYS_STAT_H
#define KW_POSIX_SYS_STAT_H

#include <kw/posix_abi.h>
#include "sys/types.h"

#define S_IFMT      KW_S_IFMT
#define S_IFCHR     KW_S_IFCHR
#define S_IFDIR     KW_S_IFDIR
#define S_IFREG     KW_S_IFREG

/* What st_mode says: a file, a directory, the console. */
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)

/* The functions kw_posix_<name>(). */
int stat(const char *path, struct stat *st);
int fstat(int fd, struct stat *st);
int mkdir(const char *path, mode_t mode);

#endif /* KW_POSIX_SYS_STAT_H */
