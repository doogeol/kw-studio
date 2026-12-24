/* <pthread.h> for programs. Reference: kw/posix.h. The functions return 0 or an error number and leave errno alone.
 *
 * A program gives each thread its stack: pthread_attr_init(), pthread_attr_setstack(), then pthread_create(). */
#ifndef KW_POSIX_PTHREAD_H
#define KW_POSIX_PTHREAD_H

#include "kw/posix_abi.h"
#include "errno.h"
#include "sched.h"
#include "time.h"

typedef kw_px_handle_t          pthread_t;
typedef kw_px_handle_t          pthread_mutex_t;
typedef kw_px_handle_t          pthread_cond_t;
typedef struct kw_pthread_attr  pthread_attr_t;
typedef uint32_t                pthread_mutexattr_t;    /* not used: every attr of a mutex or a condition is NULL */
typedef uint32_t                pthread_condattr_t;

/* Static objects: created by the first call that uses them. */
#define PTHREAD_MUTEX_INITIALIZER   KW_PX_STATIC_INIT
#define PTHREAD_COND_INITIALIZER    KW_PX_STATIC_INIT
#define PTHREAD_CREATE_DETACHED     KW_PTHREAD_CREATE_DETACHED
#define PTHREAD_CREATE_JOINABLE     KW_PTHREAD_CREATE_JOINABLE

/* Threads: the functions kw_posix_<name>(). */
int       pthread_create(pthread_t *th, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);
int       pthread_join(pthread_t th, void **ret);
void      pthread_exit(void *ret) __attribute__((noreturn));
pthread_t pthread_self(void);
int       pthread_detach(pthread_t th);

/* Mutexes. attr must be NULL. */
int pthread_mutex_init(pthread_mutex_t *m, const void *attr);
int pthread_mutex_destroy(pthread_mutex_t *m);
int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_trylock(pthread_mutex_t *m);
int pthread_mutex_unlock(pthread_mutex_t *m);

/* Condition variables. attr must be NULL. */
int pthread_cond_init(pthread_cond_t *c, const void *attr);
int pthread_cond_destroy(pthread_cond_t *c);
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m);
int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *abs);
int pthread_cond_signal(pthread_cond_t *c);
int pthread_cond_broadcast(pthread_cond_t *c);

/* ---- compiled into the program. Any context ---- */
/* A joinable thread without a stack, which pthread_attr_setstack() has to give it. 0. */
static inline int pthread_attr_init(pthread_attr_t *a)
{
    a->is_initialized = 1;
    a->stackaddr = NULL;
    a->stacksize = 0;
    a->contentionscope = a->inheritsched = a->schedpolicy = a->schedparam = 0;
    a->detachstate = PTHREAD_CREATE_JOINABLE;
    return 0;
}

/* The attributes are not valid any more. 0. */
static inline int pthread_attr_destroy(pthread_attr_t *a)
{
    a->is_initialized = 0;
    return 0;
}

/* The stack: `size` bytes from the lowest address addr. Stores both; pthread_create() checks them. 0. */
static inline int pthread_attr_setstack(pthread_attr_t *a, void *addr, size_t size)
{
    a->stackaddr = addr;
    a->stacksize = (int)size;
    return 0;
}

/* state: PTHREAD_CREATE_JOINABLE or PTHREAD_CREATE_DETACHED. 0; EINVAL. */
static inline int pthread_attr_setdetachstate(pthread_attr_t *a, int state)
{
    if (state != PTHREAD_CREATE_JOINABLE && state != PTHREAD_CREATE_DETACHED)
        return EINVAL;
    a->detachstate = state;
    return 0;
}

/* Not 0 if both handles name the same thread. */
static inline int pthread_equal(pthread_t a, pthread_t b)
{
    return a == b;
}

#endif /* KW_POSIX_PTHREAD_H */
