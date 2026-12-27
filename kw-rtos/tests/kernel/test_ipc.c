/* kw-rtos host tests: condition variable, queues, pipe, mailbox, poll, heap.
 * kw-rtos 조건 변수, 큐, 파이프, 메일박스, poll, 힙의 호스트 테스트. */
#include "kw_test_pool.h"
#include <kw/kw_arch.h>

/* ---- 18. condition variable: bounded buffer ----------------------------
 * 18. 조건 변수를 사용하는 크기 제한 버퍼 */
static kw_mutex_t bb_mtx;
static kw_cond_t bb_not_empty, bb_not_full;
static uint32_t bb_buf[4], bb_count, bb_sum;
#define BB_ITEMS 800

static void bb_producer(void *arg)
{
    uint32_t i;
    (void)arg;
    for (i = 1; i <= BB_ITEMS; i++) {
        kw_mutex_lock(&bb_mtx, KW_FOREVER);
        while (bb_count == 4)
            kw_cond_wait(&bb_not_full, &bb_mtx, KW_FOREVER);
        bb_buf[bb_count++] = i;
        kw_cond_signal(&bb_not_empty);
        kw_mutex_unlock(&bb_mtx);
    }
    kw_sem_give(&done);
}

static void bb_consumer(void *arg)
{
    uint32_t i, sum = 0;
    (void)arg;
    for (i = 0; i < BB_ITEMS; i++) {
        kw_mutex_lock(&bb_mtx, KW_FOREVER);
        while (bb_count == 0)
            kw_cond_wait(&bb_not_empty, &bb_mtx, KW_FOREVER);
        sum += bb_buf[--bb_count];
        kw_cond_broadcast(&bb_not_full);
        kw_mutex_unlock(&bb_mtx);
    }
    __atomic_add_fetch(&bb_sum, sum, __ATOMIC_SEQ_CST);
    kw_sem_give(&done);
}

static void test_condvar(void)
{
    kw_mutex_init(&bb_mtx);
    kw_cond_init(&bb_not_empty);
    kw_cond_init(&bb_not_full);
    bb_count = bb_sum = 0;
    CHECK(kw_cond_wait(&bb_not_empty, &bb_mtx, 5) == KW_EPERM);  /* not owner / 소유자가 아니다 */
    kw_mutex_lock(&bb_mtx, KW_FOREVER);
    CHECK(kw_cond_wait(&bb_not_empty, &bb_mtx, 5) == KW_ETIMEOUT);
    CHECK(bb_mtx.owner == kw_thread_self());    /* re-acquired / 다시 획득했다 */
    kw_mutex_unlock(&bb_mtx);
    spawn("bb-p", bb_producer, NULL, 12, KW_AFFINITY_ANY);
    spawn("bb-p", bb_producer, NULL, 13, KW_AFFINITY_ANY);
    spawn("bb-c", bb_consumer, NULL, 12, KW_AFFINITY_ANY);
    spawn("bb-c", bb_consumer, NULL, 11, KW_AFFINITY_ANY);
    wait_done(4);
    CHECK(bb_sum == 2u * (BB_ITEMS * (BB_ITEMS + 1u) / 2u));
    CHECK(bb_count == 0);
}

/* ---- 19. queue / FIFO / LIFO / stack -----------------------------------
 * 19. 큐, FIFO, LIFO, 스택 */
typedef struct { void *link; uint32_t v; } qitem_t;
static kw_fifo_t fifo;
static volatile uint32_t fifo_got;

static void fifo_getter(void *arg)
{
    qitem_t *it = (qitem_t *)kw_fifo_get(&fifo, KW_FOREVER);
    (void)arg;
    fifo_got = it ? it->v : 0;
    kw_sem_give(&done);
}

static void fifo_isr_put(void *arg) { kw_fifo_put(&fifo, arg); }

static void test_queue_stack(void)
{
    static qitem_t items[5];
    kw_lifo_t lifo;
    kw_stack_t st;
    uintptr_t sbuf[3], v = 0;
    uint32_t i;

    kw_fifo_init(&fifo);
    kw_lifo_init(&lifo);
    for (i = 0; i < 5; i++)
        items[i].v = i + 1;
    CHECK(kw_fifo_get(&fifo, KW_NO_WAIT) == NULL);
    CHECK(kw_fifo_get(&fifo, 5) == NULL);                   /* timeout / 시간 초과 */
    for (i = 0; i < 4; i++)
        kw_fifo_put(&fifo, &items[i]);
    CHECK(kw_queue_peek(&fifo) == &items[0]);
    CHECK(kw_queue_remove(&fifo, &items[2]) == KW_OK);
    CHECK(kw_queue_remove(&fifo, &items[2]) == KW_EINVAL);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 1);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 2);
    CHECK(((qitem_t *)kw_fifo_get(&fifo, KW_NO_WAIT))->v == 4);
    CHECK(kw_queue_is_empty(&fifo));
    /* A blocked getter receives an item put from an interrupt.
     * 대기 중인 수신자가 인터럽트에서 넣은 항목을 받는다. */
    fifo_got = 0;
    spawn("fifo", fifo_getter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    kw_sim_isr(0, fifo_isr_put, &items[4]);
    wait_done(1);
    CHECK(fifo_got == 5);

    for (i = 0; i < 3; i++)
        kw_lifo_put(&lifo, &items[i]);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 3);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 2);
    CHECK(((qitem_t *)kw_lifo_get(&lifo, KW_NO_WAIT))->v == 1);

    kw_stack_init(&st, sbuf, 3);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_stack_pop(&st, &v, 5) == KW_ETIMEOUT);
    CHECK(kw_stack_push(&st, 10) == KW_OK);
    CHECK(kw_stack_push(&st, 20) == KW_OK);
    CHECK(kw_stack_push(&st, 30) == KW_OK);
    CHECK(kw_stack_push(&st, 40) == KW_ENOMEM);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 30);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 20);
    CHECK(kw_stack_pop(&st, &v, KW_NO_WAIT) == KW_OK && v == 10);
}

/* ---- 20. pipe: byte stream across threads ------------------------------
 * 20. 스레드 간 바이트 스트림을 전달하는 파이프 */
static kw_pipe_t pipe_obj;
static uint8_t pipe_buf[64];
#define PIPE_TOTAL 20000u
static volatile int pipe_bad;

static void pipe_writer(void *arg)
{
    uint8_t chunk[150];
    uint32_t sent = 0;
    (void)arg;
    while (sent < PIPE_TOTAL) {
        uint32_t n = 1 + (sent * 7u) % sizeof(chunk), i;
        if (n > PIPE_TOTAL - sent)
            n = PIPE_TOTAL - sent;
        for (i = 0; i < n; i++)
            chunk[i] = (uint8_t)((sent + i) * 31u);
        if (kw_pipe_write(&pipe_obj, chunk, n, KW_FOREVER) != (int)n)
            pipe_bad = 1;
        sent += n;
    }
    kw_sem_give(&done);
}

static void pipe_reader(void *arg)
{
    uint8_t chunk[37];
    uint32_t got = 0;
    (void)arg;
    while (got < PIPE_TOTAL) {
        int n = kw_pipe_read(&pipe_obj, chunk, sizeof(chunk), KW_FOREVER), i;
        if (n <= 0) {
            pipe_bad = 1;
            break;
        }
        for (i = 0; i < n; i++)
            if (chunk[i] != (uint8_t)((got + (uint32_t)i) * 31u))
                pipe_bad = 1;
        got += (uint32_t)n;
    }
    kw_sem_give(&done);
}

static void test_pipe(void)
{
    uint8_t tmp[100] = { 0 };
    kw_pipe_init(&pipe_obj, pipe_buf, sizeof(pipe_buf));
    pipe_bad = 0;
    CHECK(kw_pipe_read(&pipe_obj, tmp, 10, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_pipe_read(&pipe_obj, tmp, 10, 5) == KW_ETIMEOUT);
    CHECK(kw_pipe_write(&pipe_obj, tmp, 100, KW_NO_WAIT) == 64);  /* partial / 일부만 처리한다 */
    CHECK(kw_pipe_write(&pipe_obj, tmp, 10, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_pipe_write(&pipe_obj, tmp, 10, 5) == KW_ETIMEOUT);
    CHECK(kw_pipe_read(&pipe_obj, tmp, 100, KW_NO_WAIT) == 64);
    spawn("pipe-w", pipe_writer, NULL, 12, KW_AFFINITY_ANY);
    spawn("pipe-r", pipe_reader, NULL, 12, KW_AFFINITY_ANY);
    wait_done(2);
    CHECK(pipe_bad == 0);
    CHECK(pipe_obj.count == 0);
}

/* ---- 21. mailbox -------------------------------------------------------
 * 21. 메일박스 */
static kw_mbox_t mbox;
static kw_thread_t *mb_rx_a, *mb_rx_b;
static char mb_text_a[16], mb_text_b[16];
static uint32_t mb_info_a, mb_size_a;
static kw_thread_t *mb_from_a;

static void mb_receiver_a(void *arg)
{
    kw_mbox_msg_t m = { mb_text_a, 4, 0, NULL };    /* small buffer: truncates / 버퍼가 작아 잘린다 */
    (void)arg;
    CHECK(kw_mbox_get(&mbox, &m, KW_FOREVER) == KW_OK);
    mb_info_a = m.info;
    mb_size_a = m.size;
    mb_from_a = m.peer;
    kw_sem_give(&done);
}

static void mb_receiver_b(void *arg)
{
    kw_mbox_msg_t m = { mb_text_b, sizeof(mb_text_b), 0, NULL };
    (void)arg;
    CHECK(kw_mbox_get(&mbox, &m, KW_FOREVER) == KW_OK);
    kw_sem_give(&done);
}

static void test_mailbox(void)
{
    kw_mbox_msg_t m;
    char nothing[4];

    kw_mbox_init(&mbox);
    m.data = nothing; m.size = 4; m.info = 0; m.peer = NULL;
    CHECK(kw_mbox_get(&mbox, &m, KW_NO_WAIT) == KW_EAGAIN);
    m.size = 4;
    CHECK(kw_mbox_put(&mbox, &m, 5) == KW_ETIMEOUT);    /* nobody receiving / 받는 쪽이 없다 */

    mb_rx_a = spawn("mb-a", mb_receiver_a, NULL, 9, KW_AFFINITY_ANY);
    mb_rx_b = spawn("mb-b", mb_receiver_b, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    /* Addressed to B although A waits first.
     * A가 먼저 기다리지만 수신자는 B로 지정했다. */
    m.data = "to-b"; m.size = 5; m.info = 22; m.peer = mb_rx_b;
    CHECK(kw_mbox_put(&mbox, &m, 100) == KW_OK);
    wait_done(1);
    CHECK(mb_text_b[0] == 't' && mb_text_b[3] == 'b' && mb_text_a[0] == 0);
    m.data = "hello-a"; m.size = 8; m.info = 11; m.peer = NULL;
    CHECK(kw_mbox_put(&mbox, &m, 100) == KW_OK);
    CHECK(m.size == 4);                                 /* receiver took 4 / 수신자가 4개를 가져갔다 */
    wait_done(1);
    CHECK(mb_info_a == 11 && mb_size_a == 4 && mb_text_a[0] == 'h');
    CHECK(mb_from_a == kw_thread_self());
}

/* ---- 22. poll ----------------------------------------------------------
 * 22. poll 검사 */
static kw_sem_t p_sem;
static kw_msgq_t p_mq;
static uint32_t p_mq_buf[2];
static kw_queue_t p_q;
static kw_evt_t p_evt;
static kw_poll_signal_t p_sig;
static volatile uint32_t poll_seen;
static volatile int poll_rounds;

static void poller(void *arg)
{
    kw_poll_event_t ev[5];
    uint32_t v;
    (void)arg;
    kw_poll_event_init(&ev[0], KW_POLL_SEM, &p_sem, 0);
    kw_poll_event_init(&ev[1], KW_POLL_MSGQ, &p_mq, 0);
    kw_poll_event_init(&ev[2], KW_POLL_QUEUE, &p_q, 0);
    kw_poll_event_init(&ev[3], KW_POLL_EVT, &p_evt, 0x4);
    kw_poll_event_init(&ev[4], KW_POLL_SIGNAL, &p_sig, 0);
    for (;;) {
        if (kw_poll(ev, 5, KW_FOREVER) != KW_OK)
            break;
        if (ev[0].ready && kw_sem_take(&p_sem, KW_NO_WAIT) == KW_OK)
            poll_seen |= 1;
        if (ev[1].ready && kw_msgq_recv(&p_mq, &v, KW_NO_WAIT) == KW_OK)
            poll_seen |= 2;
        if (ev[2].ready && kw_queue_get(&p_q, KW_NO_WAIT))
            poll_seen |= 4;
        if (ev[3].ready) {
            kw_evt_clear(&p_evt, 0x4);
            poll_seen |= 8;
        }
        poll_rounds++;
        if (ev[4].ready)
            break;
    }
    poll_seen |= 16;
    kw_sem_give(&done);
}

static void test_poll(void)
{
    static qitem_t item;
    kw_poll_event_t ev[2];
    uint32_t v = 5;

    kw_sem_init(&p_sem, 0, 10);
    kw_msgq_init(&p_mq, p_mq_buf, sizeof(p_mq_buf[0]), 2);
    kw_queue_init(&p_q);
    kw_evt_init(&p_evt);
    kw_poll_signal_init(&p_sig);
    poll_seen = 0;
    poll_rounds = 0;

    kw_poll_event_init(&ev[0], KW_POLL_SEM, &p_sem, 0);
    kw_poll_event_init(&ev[1], KW_POLL_MSGQ, &p_mq, 0);
    CHECK(kw_poll(ev, 2, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_poll(ev, 2, 5) == KW_ETIMEOUT);
    kw_sem_give(&p_sem);
    CHECK(kw_poll(ev, 2, 5) == KW_OK && ev[0].ready && !ev[1].ready);
    kw_sem_take(&p_sem, KW_NO_WAIT);

    spawn("poller", poller, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(poll_seen == 0);
    kw_sem_give(&p_sem);            kw_thread_sleep(3); CHECK(poll_seen == 1);
    kw_msgq_send(&p_mq, &v, 0);     kw_thread_sleep(3); CHECK(poll_seen == 3);
    kw_queue_append(&p_q, &item);   kw_thread_sleep(3); CHECK(poll_seen == 7);
    kw_evt_set(&p_evt, 0x3);        kw_thread_sleep(3); CHECK(poll_seen == 7);  /* other bits / 다른 비트 */
    kw_evt_set(&p_evt, 0x4);        kw_thread_sleep(3); CHECK(poll_seen == 15);
    CHECK(poll_rounds == 4);        /* no spurious wake-ups / 불필요한 깨우기가 없다 */
    kw_poll_signal_raise(&p_sig, 7);
    wait_done(1);
    CHECK(poll_seen == 31 && p_sig.result == 7);
    kw_poll_signal_reset(&p_sig);
    CHECK(p_sig.signaled == 0);
}

/* ---- 23. heap ----------------------------------------------------------
 * 23. 힙 */
static kw_heap_t heap;
static uint8_t heap_mem[4096 - 16 + KW_HEAP_OVERHEAD] __attribute__((aligned(8)));
static volatile int heap_bad;
static volatile void *heap_late;

static void heap_stress(void *arg)
{
    uint32_t seed = (uint32_t)(uintptr_t)arg, i, j;
    void *held[6] = { 0 };
    uint32_t sizes[6] = { 0 };
    for (i = 0; i < 1500; i++) {
        uint32_t k = (seed = seed * 1103515245u + 12345u) >> 16;
        uint32_t slot = k % 6;
        if (held[slot]) {
            uint8_t *p = (uint8_t *)held[slot];
            for (j = 0; j < sizes[slot]; j++)
                if (p[j] != (uint8_t)(slot + seed * 0 + (uintptr_t)arg))
                    heap_bad = 1;
            kw_heap_free(&heap, held[slot]);
            held[slot] = NULL;
        } else {
            sizes[slot] = 1 + (k >> 3) % 120;
            held[slot] = kw_heap_alloc(&heap, sizes[slot], 2000);
            if (!held[slot]) {
                heap_bad = 1;
                continue;
            }
            if ((uintptr_t)held[slot] & 7u)
                heap_bad = 1;
            for (j = 0; j < sizes[slot]; j++)
                ((uint8_t *)held[slot])[j] = (uint8_t)(slot + (uintptr_t)arg);
        }
    }
    for (i = 0; i < 6; i++)
        kw_heap_free(&heap, held[i]);
    kw_sem_give(&done);
}

static void heap_waiter(void *arg)
{
    (void)arg;
    heap_late = kw_heap_alloc(&heap, 3000, KW_FOREVER);  /* blocks until freed / 해제할 때까지 대기한다 */
    kw_sem_give(&done);
}

static void test_heap(void)
{
    void *a, *b, *c;
    uint32_t total;

    CHECK(kw_heap_init(&heap, heap_mem, sizeof(heap_mem)) == KW_OK);
    total = heap.free_bytes;
    heap_bad = 0;
    a = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    b = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    c = kw_heap_alloc(&heap, 1000, KW_NO_WAIT);
    CHECK(a && b && c && a != b && b != c);
    CHECK(kw_heap_alloc(&heap, 2000, KW_NO_WAIT) == NULL);
    CHECK(kw_heap_alloc(&heap, 2000, 5) == NULL);           /* timeout / 시간 초과 */
    kw_heap_free(&heap, b);
    CHECK(kw_heap_alloc(&heap, 1500, KW_NO_WAIT) == NULL);  /* fragmented / 단편화된 상태 */
    heap_late = NULL;
    spawn("heap-w", heap_waiter, NULL, 9, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    CHECK(heap_late == NULL);
    kw_heap_free(&heap, a);
    kw_thread_sleep(3);
    CHECK(heap_late == NULL);       /* still not enough in one piece / 연속된 공간이 아직 부족하다 */
    kw_heap_free(&heap, c);         /* coalesces into one block / 한 블록으로 합쳐진다 */
    wait_done(1);
    CHECK(heap_late != NULL);
    kw_heap_free(&heap, (void *)heap_late);
    CHECK(heap.free_bytes == total);

    spawn("heap-s", heap_stress, (void *)(uintptr_t)1, 12, KW_AFFINITY_ANY);
    spawn("heap-s", heap_stress, (void *)(uintptr_t)2, 12, KW_AFFINITY_ANY);
    spawn("heap-s", heap_stress, (void *)(uintptr_t)3, 13, KW_AFFINITY_ANY);
    wait_done(3);
    CHECK(heap_bad == 0);
    CHECK(heap.free_bytes == total);
    a = kw_heap_alloc(&heap, total - 16, KW_NO_WAIT);       /* fully merged / 모두 병합됐다 */
    CHECK(a != NULL);
    kw_heap_free(&heap, a);
}

/* ---- everybody who can go on is woken ----------------------------------
 * 진행할 수 있는 대기자는 모두 깨운다 */
static kw_msgq_t purge_q;
static int purge_result;

static void purge_sender(void *arg)
{
    uint32_t v = 2;

    (void)arg;
    purge_result = kw_msgq_send(&purge_q, &v, KW_FOREVER);
    kw_sem_give(&done);
}

/* The item of a sender that waits when the queue is purged is not in the queue, and the sender hears so.
 * 큐를 비울 때 대기 중인 송신자의 항목은 큐에 들어가지 않으며 송신자도 그 사실을 통보받는다. */
static void test_msgq_purge(void)
{
    static uint32_t buf[1];
    uint32_t v = 1;
    kw_thread_t *t;

    kw_msgq_init(&purge_q, buf, sizeof(v), 1);
    CHECK(kw_msgq_send(&purge_q, &v, KW_NO_WAIT) == KW_OK);
    purge_result = 99;
    t = spawn("purged", purge_sender, NULL, 5, KW_AFFINITY_ANY);
    while (kw_thread_state(t) != KW_THREAD_BLOCKED)
        kw_thread_sleep(1);
    kw_msgq_purge(&purge_q);
    wait_done(1);
    CHECK(purge_result == KW_EAGAIN);
    CHECK(kw_msgq_recv(&purge_q, &v, KW_NO_WAIT) == KW_EAGAIN);
}

static kw_heap_t wake_heap;
static uint32_t wake_got;

static void wake_waiter(void *arg)
{
    if (kw_heap_alloc(&wake_heap, 64, 5000))
        (void)__atomic_add_fetch(&wake_got, 1, __ATOMIC_SEQ_CST);
    (void)arg;
    kw_sem_give(&done);
}

/* One block that is given back has room for two waiters: both get theirs.
 * 반환된 한 블록에 두 대기자의 요청이 모두 들어가므로 둘 다 할당받는다. */
static void test_heap_wakes_all(void)
{
    static _Alignas(8) uint8_t mem[2048 + KW_HEAP_OVERHEAD];
    kw_thread_t *t[2];
    void *big;
    int i;

    CHECK(kw_heap_init(&wake_heap, mem, sizeof(mem)) == KW_OK);
    big = kw_heap_alloc(&wake_heap, 512, KW_NO_WAIT);
    CHECK(big != NULL);
    while (kw_heap_alloc(&wake_heap, 32, KW_NO_WAIT)) { }
    for (i = 0; i < 2; i++) {
        t[i] = spawn("wake", wake_waiter, NULL, 5, KW_AFFINITY_ANY);
        while (kw_thread_state(t[i]) == KW_THREAD_READY || kw_thread_state(t[i]) == KW_THREAD_RUNNING)
            kw_thread_sleep(1);
    }
    CHECK(wake_got == 0);
    kw_heap_free(&wake_heap, big);
    kw_thread_sleep(20);
    CHECK(__atomic_load_n(&wake_got, __ATOMIC_SEQ_CST) == 2);
    wait_done(2);
}

/* A number of blocks whose bytes do not fit the address space: refused before the first block is linked.
 * 전체 바이트 수가 주소 공간에 들어가지 않는 블록 수는 첫 블록을 연결하기 전에 거부한다. */
static void test_pool_range(void)
{
    static void *mem[4][2];
    static kw_pool_t p;

    CHECK(kw_pool_init(&p, mem, sizeof(mem[0]), 0xFFFFFFFFu) == KW_EINVAL);
    CHECK(kw_pool_init(&p, mem, sizeof(mem[0]), 0xFFFFFFFFu / (uint32_t)sizeof(mem[0]) + 1u) == KW_EINVAL);
    CHECK(kw_pool_init(&p, mem, 0x80000000u, 2) == KW_EINVAL);
    CHECK(kw_pool_init(&p, mem, sizeof(mem[0]), 4) == KW_OK && p.nfree == 4 && kw_pool_alloc(&p) == (void *)mem[3]);
}

/* Sizes that cannot be: refused, and who does not look at the result has an object without room, not a division by zero or a
 * write beside the buffer.
 * 불가능한 크기를 거부한다. 호출자가 결과를 확인하지 않아도 공간 없는 객체가 생길 뿐 0으로 나누거나 버퍼 밖에 쓰지 않는다. */
static void test_init_sizes(void)
{
    static uint32_t mem[8], item[4];
    static uintptr_t words[4];
    static kw_msgq_t q;
    static kw_stack_t s;
    static kw_pipe_t p;
    static const struct { uint32_t item, cap; } bad[] = { { 0, 4 }, { 4, 0 }, { 16, 0x10000001u }, { 0x80000000u, 2 }, { 4, 0xFFFFFFFFu } };
    static const uint32_t length[] = { 1, 3, 8, 5, 7 };
    uint8_t in[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, out[8];
    uintptr_t v;
    uint32_t i;

    memset(mem, 0xA5, sizeof mem);
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(kw_msgq_init(&q, mem, bad[i].item, bad[i].cap) == KW_EINVAL);
        CHECK(kw_msgq_send(&q, item, KW_NO_WAIT) == KW_EAGAIN && kw_msgq_send(&q, item, 2) == KW_ETIMEOUT);
        CHECK(kw_msgq_recv(&q, item, KW_NO_WAIT) == KW_EAGAIN && kw_msgq_count(&q) == 0);
    }
    CHECK(kw_msgq_init(&q, NULL, 4, 4) == KW_EINVAL && kw_msgq_send(&q, item, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_msgq_init(&q, mem, 4, 8) == KW_OK && kw_msgq_send(&q, item, KW_NO_WAIT) == KW_OK);

    CHECK(kw_stack_init(&s, words, 0) == KW_EINVAL && kw_stack_push(&s, 1) == KW_ENOMEM);
    CHECK(kw_stack_init(&s, NULL, 4) == KW_EINVAL && kw_stack_push(&s, 1) == KW_ENOMEM);
    CHECK(kw_stack_init(&s, words, 0xFFFFFFFFu) == KW_EINVAL && kw_stack_push(&s, 1) == KW_ENOMEM);
    CHECK(kw_stack_pop(&s, &v, KW_NO_WAIT) == KW_EAGAIN);
    CHECK(kw_stack_init(&s, words, 4) == KW_OK && kw_stack_push(&s, 1) == KW_OK);

    CHECK(kw_pipe_init(&p, NULL, 8) == KW_EINVAL);
    CHECK(kw_pipe_init(&p, mem, 0) == KW_EINVAL);
    CHECK(kw_pipe_write(&p, in, 3, KW_NO_WAIT) == KW_EAGAIN && kw_pipe_write(&p, in, 3, 2) == KW_ETIMEOUT);
    CHECK(kw_pipe_write(&p, in, 0, KW_NO_WAIT) == 0 && kw_pipe_read(&p, out, 0, KW_NO_WAIT) == 0);
    CHECK(kw_pipe_read(&p, out, 3, KW_NO_WAIT) == KW_EAGAIN);
    /* the ring goes round at every place, a full one included
     * 링이 가득 찬 경우를 포함해 모든 위치에서 처음으로 돌아간다 */
    CHECK(kw_pipe_init(&p, &mem[4], 8) == KW_OK);
    for (i = 0; i < 40; i++) {
        uint32_t n = length[i % 5];
        memset(out, 0, sizeof out);
        CHECK(kw_pipe_write(&p, in, n, KW_NO_WAIT) == (int)n && p.tail < 8);
        CHECK(kw_pipe_read(&p, out, 8, KW_NO_WAIT) == (int)n && p.head == p.tail && memcmp(in, out, n) == 0);
    }
    for (i = 1; i < 4; i++)
        CHECK(mem[i] == 0xA5A5A5A5u);
    CHECK(mem[6] == 0xA5A5A5A5u && mem[7] == 0xA5A5A5A5u);
}

KW_TESTS_BEGIN
    KW_TEST(test_condvar)
    KW_TEST(test_queue_stack)
    KW_TEST(test_pipe)
    KW_TEST(test_mailbox)
    KW_TEST(test_poll)
    KW_TEST(test_heap)
    KW_TEST(test_msgq_purge)
    KW_TEST(test_heap_wakes_all)
    KW_TEST(test_pool_range)
    KW_TEST(test_init_sizes)
KW_TESTS_END
