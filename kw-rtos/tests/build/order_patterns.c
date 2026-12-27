/* Compiled, never run: kw_atomic_get() and kw_atomic_set() are compiler barriers in every build, so the compiler must keep
 * the plain accesses on both sides of them. order_patterns.py counts the accesses in the object.
 * 컴파일만 하고 실행하지 않는다. kw_atomic_get()과 kw_atomic_set()은 모든 빌드에서 컴파일러 배리어이므로 컴파일러가 양쪽의
 * 일반 메모리 접근을 유지해야 한다. order_patterns.py가 오브젝트에서 접근 횟수를 센다. */
#include <kw/kw_atomic.h>

extern uint32_t data;
extern kw_atomic_t flag;

uint32_t pat_wait(void);
uint32_t pat_wait(void)                 /* must load `data` twice / data를 두 번 읽어야 한다. */
{
    uint32_t before = data;
    while (!kw_atomic_get(&flag)) { }
    return data - before;
}

void pat_publish(uint32_t v);
void pat_publish(uint32_t v)            /* must store `data` twice / data를 두 번 저장해야 한다. */
{
    data = v;
    kw_atomic_set(&flag, 1u);
    data = v + 1u;
}
