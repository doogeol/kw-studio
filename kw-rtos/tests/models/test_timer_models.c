/* Self test of the models of timers: the invented one of driver xtimer, SysTick and the CLINT, on the simulated bus. What a
 * driver relies on, and what the model must refuse. */
#include <stdio.h>
#include "clint_model.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "systick_model.h"
#include "timer/xtimer.h"
#include "xtimer_model.h"
#include <kw/reg.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BASE    0x2000u
#define LINE    4u
static uint32_t rd(uint32_t off) { return kw_reg_read32(BASE + off); }
static void wr(uint32_t off, uint32_t val) { kw_reg_write32(BASE + off, val); }

static void place(const struct kw_sim_model_ops *ops, void *model, uint32_t size)
{
    static struct kw_sim_region r;

    r = (struct kw_sim_region){ BASE, size, ops, model, "timer" };
    CHECK(kw_sim_bus_map(&r) == 0);
}

/* 1 if the last action broke `n` rules; forgets them. */
static int broken(uint32_t n)
{
    uint32_t seen = kw_sim_violations;

    kw_sim_violations = 0;
    return seen == n;
}

/* ---- xtimer ---- */
static struct xtimer_model x;
static struct clk_reg_model clk;

static void test_xtimer(void)
{
    struct kw_sim_model_cfg cfg = { .irq = { LINE }, .param = { 0xFFFFFFF0u, 2000000u, 0x10u, 3u }, .link = { &clk } };

    kw_sim_bus_reset();
    kw_stub_reset();
    clk_reg_model_init(&clk, &kw_sim_host_env, NULL);
    clk_reg_model_set(&clk, 0x10u, 1u << 3);
    xtimer_model_init(&x, &kw_sim_host_env, &cfg);
    place(&xtimer_model_ops, &x, 0x20u);
    kw_sim_time_advance(10);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFF0u);                     /* off */
    wr(XTIMER_CTRL, XTIMER_CTRL_EN);
    kw_sim_time_advance(4);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFF8u);
    wr(XTIMER_PRESCALE, 1);
    kw_sim_time_advance(10);
    CHECK(rd(XTIMER_COUNT) == 2u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);      /* CMP is 0 after the reset */
    CHECK(kw_sim_irq_level(LINE) == 0);
    wr(XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_IE);
    CHECK(kw_sim_irq_level(LINE) == 1);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    CHECK(kw_sim_irq_level(LINE) == 0);
    wr(XTIMER_CMP, 2);                                          /* it has this value already: no match until it comes again */
    kw_sim_time_advance(100);
    CHECK(rd(XTIMER_STATUS) == 0u && x.matches == 1u);
    wr(XTIMER_CMP, 103);
    kw_sim_time_advance(1);
    CHECK(kw_sim_irq_level(LINE) == 1 && rd(XTIMER_CMP) == 103u);
    kw_sim_time_advance(0xFFFFFFFFu);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    CHECK(rd(XTIMER_COUNT) == 102u && rd(XTIMER_STATUS) == 0u);
    kw_sim_time_advance(1);
    CHECK(rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);            /* 2^32 counts later */
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    /* Periodic: CMP moves when MATCH becomes set, and not while it is set. */
    wr(XTIMER_CTRL, XTIMER_CTRL_EN | XTIMER_CTRL_PERIODIC);
    wr(XTIMER_PERIOD, 10);
    wr(XTIMER_CMP, 110);
    kw_sim_time_advance(35);
    CHECK(rd(XTIMER_CMP) == 120u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH);
    wr(XTIMER_STATUS, XTIMER_STATUS_MATCH);
    kw_sim_time_advance(35);
    CHECK(rd(XTIMER_CMP) == 120u && rd(XTIMER_STATUS) == 0u);   /* passed while MATCH was set: lost */
    wr(XTIMER_FORCE, 1);
    CHECK(rd(XTIMER_CMP) == 130u && rd(XTIMER_STATUS) == XTIMER_STATUS_MATCH && x.forced == 1u);
    CHECK(broken(0));
    wr(XTIMER_COUNT, 0);
    CHECK(broken(1));
    wr(XTIMER_CTRL, 8);
    CHECK(broken(1));
    (void)kw_reg_read16(BASE + XTIMER_CMP);
    CHECK(broken(1));
    wr(XTIMER_CTRL, XTIMER_CTRL_EN);
    (void)xtimer_model_count(&x);
    clk_reg_model_set(&clk, 0x10u, 0u);
    kw_sim_time_advance(1000);
    CHECK(rd(XTIMER_COUNT) == 0xFFFFFFFFu && broken(1));        /* without a clock */
    clk_reg_model_set(&clk, 0x10u, 1u << 3);
    CHECK(rd(XTIMER_COUNT) == 173u && broken(0));               /* it has stood still */
}

/* ---- SysTick ---- */
#define SYST_CSR    0x0u
#define SYST_RVR    0x4u
#define SYST_CVR    0x8u
#define SYST_CALIB  0xCu
#define COUNTFLAG   (1u << 16)

static void test_systick(void)
{
    static struct systick_model s;
    struct kw_sim_model_cfg cfg = { .irq = { LINE }, .param = { 8000000u, 0, 79999u } };
    uint32_t v;

    kw_sim_bus_reset();
    systick_model_init(&s, &kw_sim_host_env, &cfg);
    place(&systick_model_ops, &s, 0x10u);
    CHECK(rd(SYST_CSR) == 4u && rd(SYST_CALIB) == (1u << 31 | 79999u) && rd(SYST_CVR) != 0u);
    wr(SYST_RVR, 7999);                                         /* 1 ms */
    wr(SYST_CVR, 123);                                          /* any value: 0 */
    CHECK(rd(SYST_CVR) == 0u && s.pends == 0u);
    wr(SYST_CSR, 7);
    kw_sim_time_advance(1);
    CHECK(rd(SYST_CVR) == 7999u - 7u);                          /* the first of the 8 clocks has loaded it */
    kw_sim_time_advance(998);
    CHECK(rd(SYST_CVR) == 8u && s.pends == 0u && kw_sim_irq_level(LINE) == 0);
    kw_sim_time_advance(1);
    CHECK(rd(SYST_CVR) == 0u && s.pends == 1u && kw_sim_irq_level(LINE) == 1);
    v = rd(SYST_CSR);
    CHECK((v & COUNTFLAG) != 0u && rd(SYST_CSR) == 7u);         /* the read clears the flag */
    systick_model_taken(&s);
    CHECK(kw_sim_irq_level(LINE) == 0);
    kw_sim_time_advance(1000);
    CHECK(s.pends == 2u && rd(SYST_CVR) == 0u);
    wr(SYST_CVR, 0);
    CHECK((rd(SYST_CSR) & COUNTFLAG) == 0u);                    /* and so does a write of the counter */
    wr(SYST_CSR, 5);                                            /* without the exception */
    kw_sim_time_advance(1000);
    CHECK(s.pends == 2u && (rd(SYST_CSR) & COUNTFLAG) != 0u);
    wr(SYST_CSR, 4);
    v = rd(SYST_CVR);
    kw_sim_time_advance(500);
    CHECK(rd(SYST_CVR) == v);                                   /* off */
    wr(SYST_RVR, 0);
    wr(SYST_CSR, 7);
    kw_sim_time_advance(100000);
    CHECK(rd(SYST_CVR) == 0u && s.pends == 2u);                 /* RVR = 0: no tick any more */
    CHECK(broken(0));
    wr(SYST_RVR, 0x01000000u);
    CHECK(broken(1));
    wr(SYST_CALIB, 0);
    CHECK(broken(1));
    cfg.param[1] = 1000000u;                                    /* a chip with a reference clock */
    systick_model_init(&s, &kw_sim_host_env, &cfg);
    CHECK(rd(SYST_CSR) == 0u && rd(SYST_CALIB) >> 31 == 0u);
    wr(SYST_RVR, 99);
    wr(SYST_CVR, 0);
    wr(SYST_CSR, 3);
    kw_sim_time_advance(100);
    CHECK(s.pends == 1u && rd(SYST_CVR) == 0u && broken(0));
}

/* ---- CLINT ---- */
static uint64_t mtime(void)                     /* as RV32 code reads it */
{
    uint32_t high, low;

    do {
        high = rd(CLINT_MODEL_MTIME + 4u);
        low = rd(CLINT_MODEL_MTIME);
    } while (high != rd(CLINT_MODEL_MTIME + 4u));
    return (uint64_t)high << 32 | low;
}

static void test_clint(void)
{
    static struct clint_model c;
    struct kw_sim_model_cfg cfg = { .irq = { 8, 12 }, .param = { 2 } };
    uint32_t cmp = CLINT_MODEL_MTIMECMP(1);

    kw_sim_bus_reset();
    clint_model_init(&c, &kw_sim_host_env, &cfg);
    place(&clint_model_ops, &c, CLINT_MODEL_SIZE);
    CHECK(clint_model_mtip(&c, 0) && clint_model_mtip(&c, 1) && kw_sim_irq_level(9) == 1);      /* mtimecmp is not reset */
    wr(CLINT_MODEL_MTIME, 0xFFFFFF00u);
    CHECK(mtime() == 0xFFFFFF00u);
    /* From 0x0_FFFFFFFF to 0x1_00000100, in the order of the specification: all ones, high, low. */
    wr(cmp + 4u, 0);
    wr(cmp, 0xFFFFFFFFu);
    CHECK(!clint_model_mtip(&c, 1) && kw_sim_irq_level(9) == 0 && kw_sim_irq_level(8) == 1);
    c.rises[1] = 0;
    wr(cmp, 0xFFFFFFFFu);
    wr(cmp + 4u, 1);
    wr(cmp, 0x100u);
    CHECK(c.rises[1] == 0u);
    kw_sim_time_advance(0x1FF);
    CHECK(c.rises[1] == 0u && mtime() == 0x1000000FFull);
    kw_sim_time_advance(1);
    CHECK(c.rises[1] == 1u && kw_sim_irq_level(9) == 1 && mtime() == 0x100000100ull);
    /* Low word first: the new low word with the old high one lies in the past, and the interrupt comes too early. */
    wr(cmp, 0xFFFFFFFFu);
    wr(cmp + 4u, 1);
    c.rises[1] = 0;
    wr(cmp, 0x10u);
    wr(cmp + 4u, 2);
    CHECK(c.rises[1] == 1u && !clint_model_mtip(&c, 1));
    wr(CLINT_MODEL_MSIP(1), 1);
    CHECK(kw_sim_irq_level(13) == 1 && kw_sim_irq_level(12) == 0 && rd(CLINT_MODEL_MSIP(1)) == 1u && rd(CLINT_MODEL_MSIP(0)) == 0u);
    wr(CLINT_MODEL_MSIP(1), 0xFFFFFFFEu);
    CHECK(kw_sim_irq_level(13) == 0 && broken(0));
    wr(CLINT_MODEL_MSIP(2), 1);                                 /* there is no hart 2 */
    CHECK(broken(1));
    (void)rd(CLINT_MODEL_MTIMECMP(2));
    CHECK(broken(1));
}

int main(void)
{
    CHECK(xtimer_model_desc.size == sizeof x && xtimer_model_desc.ops == &xtimer_model_ops);
    test_xtimer();
    test_systick();
    test_clint();
    CHECK(kw_sim_violations == 0u);
    if (failures != 0)
        printf("last violation: %s\n", kw_sim_last_violation());
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
