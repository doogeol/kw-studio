/* The far ends of the simulated serial ports, for the serial tests on the real kernel: feeding, taking, waiting.
 * 실제 커널의 직렬 통신 테스트에 쓰는 모의 직렬 포트 반대편이다. 데이터를 넣거나 가져오고 기다린다. */
#ifndef SERIAL_BENCH_H
#define SERIAL_BENCH_H

#include <unistd.h>
#include "kw_test_pool.h"
#include "devicetree_generated.h"
#include <kw/console.h>
#include <kw/drv_arch.h>
#include <kw/drivers/serial.h>
#include <kw/kw_arch.h>
#include <kw/kw_fault.h>
#include "kw_sim.h"
#include "kw_sim_bus.h"
#include "serial/xuart.h"
#include "serial_test_drv.h"
#include "xuart_model.h"

#define RX KW_CFG_SERIAL_RX_RING
#define TX KW_CFG_SERIAL_TX_RING

/* Waits, tick by tick, until the condition holds.
 * 조건이 충족될 때까지 한 틱씩 기다린다. */
#define UNTIL(cond) do { \
        uint32_t left_ = 20000; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

static inline uint32_t value(const uint32_t *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static inline void set(uint32_t *p, uint32_t v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static inline uint32_t add(uint32_t *p, uint32_t n) { return __atomic_add_fetch(p, n, __ATOMIC_SEQ_CST); }

/* ---- a model, used while the cores run ----------------------------------------------------------------
 * 코어 실행 중 사용하는 모델 */
struct wire {
    struct xuart_model *m;
    enum { FEED, FEED_ERR, TAKE, ROOM, HOLD, FREEZE, IDLE } op;
    const uint8_t *in;
    uint8_t *out;
    uint32_t n, r;
};

static inline void wire_fn(void *arg)
{
    struct wire *w = arg;

    switch (w->op) {
    case FEED:     w->r = xuart_model_feed(w->m, w->in, w->n); break;
    case FEED_ERR: w->r = xuart_model_feed_err(w->m, w->in[0], w->n); break;
    case TAKE:     w->r = xuart_model_take(w->m, w->out, w->n); break;
    case ROOM:     w->r = xuart_model_room(w->m); break;
    case HOLD:     xuart_model_hold(w->m, (int)w->n); break;
    case FREEZE:   xuart_model_freeze(w->m, (int)w->n); break;
    case IDLE:     w->r = w->m->tx_count == 0u && !w->m->shifting; break;
    }
}

static inline uint32_t wire(struct xuart_model *m, int op, const void *in, void *out, uint32_t n)
{
    struct wire w = { .m = m, .in = in, .out = out, .n = n };

    w.op = op;
    kw_sim_bus_call(wire_fn, &w);
    return w.r;
}
static inline uint32_t feed(struct xuart_model *m, const void *b, uint32_t n) { return wire(m, FEED, b, NULL, n); }
static inline uint32_t feed_err(struct xuart_model *m, uint8_t b, uint32_t flags) { return wire(m, FEED_ERR, &b, NULL, flags); }
static inline uint32_t take(struct xuart_model *m, void *b, uint32_t max) { return wire(m, TAKE, NULL, b, max); }
static inline uint32_t room(struct xuart_model *m) { return wire(m, ROOM, NULL, NULL, 0); }
static inline uint32_t wire_idle(struct xuart_model *m) { return wire(m, IDLE, NULL, NULL, 0); }
static inline void hold(struct xuart_model *m, uint32_t on) { (void)wire(m, HOLD, NULL, NULL, on); }
static inline void freeze(struct xuart_model *m, uint32_t on) { (void)wire(m, FREEZE, NULL, NULL, on); }

/* Collects what arrives at the far end until `n` bytes are there, or nothing has come for 2000 ticks. Returns how many.
 * 반대편에 도착한 바이트를 n개 모으거나 2000틱 동안 아무것도 오지 않을 때까지 수집한다. 모은 개수를 반환한다. */
static inline uint32_t take_all(struct xuart_model *m, void *buf, uint32_t n)
{
    uint32_t got = 0, r, quiet = 0;

    while (got < n && quiet < 2000u) {
        r = take(m, (uint8_t *)buf + got, n - got);
        got += r;
        quiet = r != 0u ? 0u : quiet + 1u;
        if (got < n)
            (void)kw_thread_sleep(1);
    }
    return got;
}

/* Puts a model at the address of a node. extra: more than the interrupt line, or NULL.
 * 노드의 주소에 모델을 배치한다. extra는 인터럽트 라인 외의 추가 정보 또는 NULL이다. */
static inline void place(struct xuart_model *m, struct kw_sim_region *r, const struct kw_sim_env *env, uintptr_t base,
                         struct kw_sim_model_cfg cfg, const char *name)
{
    xuart_model_init(m, env, &cfg);
    *r = (struct kw_sim_region){ base, 0x10, &xuart_model_ops, m, name };
    CHECK(kw_sim_bus_map(r) == KW_OK);
}

#endif
