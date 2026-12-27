/* What kw_module.c needs of the kernel, as stand-ins for one host thread: heap, spinlock, threads. For the two tests that
 * link the unchanged loader without a kernel: fuzz_harness.c and test_order.c. Each includes this file once.
 * kw_module.c에 필요한 커널 기능인 힙, 스핀락, 스레드를 호스트 스레드 하나로 대체한다. 커널 없이 원래 로더를 그대로 링크하는
 * fuzz_harness.c와 test_order.c에서 이 파일을 각각 한 번 포함한다. */
#ifndef LOADER_STUBS_H
#define LOADER_STUBS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/kw_module.h>

/* The loader did something that no input may make it do: the test ends at once.
 * 로더가 어떤 입력에서도 하면 안 되는 동작을 하면 테스트를 즉시 종료한다. */
static void stub_fail(const char *what)
{
    printf("stand-in: %s\n", what);
    fflush(stdout);
    abort();
}

/* ---- spinlock -----------------------------------------------------------------
 * 스핀락 */
static int stub_locked;
uint32_t kw_spin_lock(kw_spinlock_t *l)
{
    if (l->locked || stub_locked)
        stub_fail("a lock is taken twice");
    l->locked = 1;
    stub_locked = 1;
    return 7;
}

void kw_spin_unlock(kw_spinlock_t *l, uint32_t key)
{
    if (!l->locked || key != 7)
        stub_fail("a lock is released that is not held");
    l->locked = 0;
    stub_locked = 0;
}

/* ---- heap: a malloc() of its own for every block, so that a sanitizer sees each byte outside ----
 * 힙에서는 블록마다 malloc()을 별도로 호출해 새니타이저가 범위 밖의 바이트를 모두 감지할 수 있게 한다 */
#define STUB_HEAP_MAX (1u << 18)
static long stub_live;                  /* blocks in use / 사용 중인 블록 수 */
static uint32_t stub_odd;
static uint8_t *stub_last;              /* the newest block / 가장 최근 블록 */

int kw_heap_init(kw_heap_t *h, void *mem, uint32_t size)
{
    (void)mem;
    h->free_bytes = size;
    return KW_OK;
}

/* Every second block is 8 bytes off a multiple of 16: more alignment than 8 is not promised.
 * 8바이트보다 큰 정렬은 보장하지 않으므로 두 블록마다 하나는 16의 배수에서 8바이트 어긋나게 한다. */
void *kw_heap_alloc(kw_heap_t *h, uint32_t size, uint32_t timeout)
{
    uint8_t *p;

    (void)h;
    (void)timeout;
    if (stub_locked)
        stub_fail("heap call with the registry locked");
    if (size > STUB_HEAP_MAX)
        return NULL;
    stub_odd ^= 8u;
    p = (uint8_t *)malloc((size_t)size + stub_odd);
    if (!p)
        stub_fail("out of memory");
    memset(p, 0xA5, (size_t)size + stub_odd);
    stub_live++;
    return stub_last = p + stub_odd;
}

static void stub_heap_free(void *p)
{
    if (!p)
        return;
    stub_live--;
    free((uint8_t *)p - ((uintptr_t)p & 8u));
}

/* ---- threads: a program never runs ------------------------------------------------
 * 스레드에서 프로그램은 실행하지 않는다 */
int kw_thread_create(kw_thread_t *t, const char *name, void (*entry)(void *), void *arg, void *stack, uint32_t size,
                     uint8_t prio, uint32_t affinity)
{
    (void)name;
    (void)entry;
    (void)arg;
    (void)affinity;
    if (size < 128u || ((uintptr_t)stack & 7u) || prio >= KW_CFG_PRIO_LEVELS)
        stub_fail("bad arguments for the thread of a program");
    memset(t, 0, sizeof(*t));
    memset(stack, 0xA5, size);          /* the arguments lie above it / 인수는 그 위에 있다 */
    return KW_OK;
}

int kw_thread_join(kw_thread_t *t, uint32_t timeout) { (void)t; (void)timeout; return KW_OK; }
kw_thread_t *kw_thread_self(void) { return NULL; }
void kw_thread_exit(void) { stub_fail("kw_thread_exit()"); }

#endif /* LOADER_STUBS_H / LOADER_STUBS_H 끝 */
