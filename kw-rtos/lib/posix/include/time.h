/* <time.h> for programs. Reference: kw/posix.h; struct timespec is struct kw_timespec of kw/posix_abi.h.
 * There is no time(): the system has no wall clock. */
#ifndef KW_POSIX_TIME_H
#define KW_POSIX_TIME_H

#include "kw/posix_abi.h"
#include "sys/types.h"

#define CLOCK_REALTIME  KW_CLOCK_REALTIME
#define CLOCK_MONOTONIC KW_CLOCK_MONOTONIC

/* The functions kw_posix_<name>(). */
int clock_gettime(clockid_t clock, struct timespec *ts);
int nanosleep(const struct timespec *req, struct timespec *rem);

#endif /* KW_POSIX_TIME_H */
