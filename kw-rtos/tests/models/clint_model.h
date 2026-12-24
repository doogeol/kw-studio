/* Behavioural model of a RISC-V CLINT ("riscv,clint0", "sifive,clint0"): one software interrupt and one 64-bit compare
 * register per hart, and a 64-bit time that all of them share. 32-bit accesses, as an RV32 makes them. */
#ifndef CLINT_MODEL_H
#define CLINT_MODEL_H

#include "kw_sim_model.h"

#define CLINT_MODEL_SIZE        0xC000u     /* bytes of the register block */
#define CLINT_MODEL_HARTS       8u
#define CLINT_MODEL_MSIP(h)     (4u * (h))              /* bit 0: software interrupt of hart h */
#define CLINT_MODEL_MTIMECMP(h) (0x4000u + 8u * (h))    /* low word; the high one follows */
#define CLINT_MODEL_MTIME       0xBFF8u                 /* low word; the high one follows */

struct clint_model {
    const struct kw_sim_env *env;
    uint32_t harts, hz, irq_timer, irq_soft;
    uint64_t t0, base;                  /* mtime was `base` at time t0 */
    uint64_t cmp[CLINT_MODEL_HARTS];
    uint32_t soft;                      /* msip bits, bit h of hart h */
    uint32_t high;                      /* MTIP of the harts at the last look */
    uint32_t rises[CLINT_MODEL_HARTS];  /* times that MTIP of the hart became pending */
};
/* Operations and description of the model for its host, see kw_sim_model.h. */
extern const struct kw_sim_model_ops clint_model_ops;
extern const struct kw_sim_model_desc clint_model_desc;

/* State after reset: mtime 0. mtimecmp is not reset; it is 0 here, the value that shows a program which relies on another
 * one, because MTIP of every hart is then pending at once. cfg: param[0] harts, 1 to 8 (0: 1); param[1] rate of mtime in Hz
 * (0: 1 MHz); irq[0], irq[1]: lines of the timer and of the software interrupt of hart 0, those of the others follow. */
void clint_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* 1 while the timer interrupt of the hart is pending: mtime >= mtimecmp. */
int clint_model_mtip(void *model, uint32_t hart);

#endif /* CLINT_MODEL_H */
