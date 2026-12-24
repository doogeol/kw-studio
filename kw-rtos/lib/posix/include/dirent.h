/* <dirent.h> for programs. Reference: kw/posix.h; struct dirent is struct kw_dirent of kw/posix_abi.h */
#ifndef KW_POSIX_DIRENT_H
#define KW_POSIX_DIRENT_H

#include <kw/posix_abi.h>

typedef struct kw_px_dir DIR;           /* never defined */

#define DT_DIR  KW_DTYPE_DIR
#define DT_REG  KW_DTYPE_REG

/* kw_posix_opendir(), kw_posix_closedir(). */
DIR *opendir(const char *path);
int  closedir(DIR *dir);

/* The next entry in the caller's *out: kw_posix_readdir(). For programs with several threads. */
int  kw_readdir(DIR *dir, struct dirent *out);

/* The next entry, or NULL at the end or on an error. It lies in a variable of the source file that calls this: the next call
 * overwrites it, also one for another directory. Threads only, one at a time. */
static inline struct dirent *readdir(DIR *dir)
{
    static struct dirent entry;

    return kw_readdir(dir, &entry) == 1 ? &entry : NULL;
}

#endif /* KW_POSIX_DIRENT_H */
