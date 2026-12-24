/* <semaphore.h> for programs. Reference: kw/posix.h, the functions kw_posix_sem_<name>(). They return -1 and set errno. */
#ifndef KW_POSIX_SEMAPHORE_H
#define KW_POSIX_SEMAPHORE_H

#include "kw/posix_abi.h"
#include "time.h"

typedef kw_px_handle_t sem_t;

int sem_init(sem_t *s, int pshared, unsigned value);
int sem_destroy(sem_t *s);
int sem_wait(sem_t *s);
int sem_trywait(sem_t *s);
int sem_timedwait(sem_t *s, const struct timespec *abs);
int sem_post(sem_t *s);
int sem_getvalue(sem_t *s, int *value);

#endif /* KW_POSIX_SEMAPHORE_H */
