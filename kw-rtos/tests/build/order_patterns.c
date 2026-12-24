/* Compiled, never run: kw_atomic_get() and kw_atomic_set() are compiler barriers in every build, so the compiler must keep
 * the plain accesses on both sides of them. order_patterns.py counts the accesses in the object. */
#include <kw/kw_atomic.h>

extern uint32_t data;
extern kw_atomic_t flag;

uint32_t pat_wait(void);
uint32_t pat_wait(void)                 /* must load `data` twice */
{
    uint32_t before = data;
    while (!kw_atomic_get(&flag)) { }
    return data - before;
}

void pat_publish(uint32_t v);
void pat_publish(uint32_t v)            /* must store `data` twice */
{
    data = v;
    kw_atomic_set(&flag, 1u);
    data = v + 1u;
}
