/* <sched.h> for programs. Reference: kw/posix.h */
#ifndef KW_POSIX_SCHED_H
#define KW_POSIX_SCHED_H

#include <kw/posix_abi.h>

/* Let another thread of the same priority run: kw_posix_sched_yield(). */
int sched_yield(void);

#endif /* KW_POSIX_SCHED_H */
