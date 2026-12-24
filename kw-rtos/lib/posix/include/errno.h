/* <errno.h> for programs. Reference: kw/posix.h, kw/posix_abi.h */
#ifndef KW_POSIX_ERRNO_H
#define KW_POSIX_ERRNO_H

#include "kw/posix_abi.h"

/* Address of errno of the calling thread: kw_posix_errno(). */
int *__errno(void);

/* Why the last call of this thread failed. No call sets it to 0. */
#define errno (*__errno())

#define EPERM         KW_PX_EPERM
#define ENOENT        KW_PX_ENOENT
#define ESRCH         KW_PX_ESRCH
#define EINTR         KW_PX_EINTR
#define EIO           KW_PX_EIO
#define ENXIO         KW_PX_ENXIO
#define E2BIG         KW_PX_E2BIG
#define ENOEXEC       KW_PX_ENOEXEC
#define EBADF         KW_PX_EBADF
#define ECHILD        KW_PX_ECHILD
#define EAGAIN        KW_PX_EAGAIN
#define ENOMEM        KW_PX_ENOMEM
#define EACCES        KW_PX_EACCES
#define EFAULT        KW_PX_EFAULT
#define EBUSY         KW_PX_EBUSY
#define EEXIST        KW_PX_EEXIST
#define EXDEV         KW_PX_EXDEV
#define ENODEV        KW_PX_ENODEV
#define ENOTDIR       KW_PX_ENOTDIR
#define EISDIR        KW_PX_EISDIR
#define EINVAL        KW_PX_EINVAL
#define ENFILE        KW_PX_ENFILE
#define EMFILE        KW_PX_EMFILE
#define ENOTTY        KW_PX_ENOTTY
#define EFBIG         KW_PX_EFBIG
#define ENOSPC        KW_PX_ENOSPC
#define ESPIPE        KW_PX_ESPIPE
#define EROFS         KW_PX_EROFS
#define EPIPE         KW_PX_EPIPE
#define EDOM          KW_PX_EDOM
#define ERANGE        KW_PX_ERANGE
#define EDEADLK       KW_PX_EDEADLK
#define ENOSYS        KW_PX_ENOSYS
#define ENOTEMPTY     KW_PX_ENOTEMPTY
#define ENAMETOOLONG  KW_PX_ENAMETOOLONG
#define ETIMEDOUT     KW_PX_ETIMEDOUT
#define ENOTSUP       KW_PX_ENOTSUP
#define EOVERFLOW     KW_PX_EOVERFLOW
#define ECANCELED     KW_PX_ECANCELED
#define EWOULDBLOCK   EAGAIN

#endif /* KW_POSIX_ERRNO_H */
