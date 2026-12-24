/* Register file: the table-driven part of a behavioural model. A table says what each register is,
 * two callbacks add behaviour. Violations reported by itself: an offset without a register, an access
 * of another width, a write to a register without a writable bit, a 1 written to a read-only or
 * reserved bit. It depends only on kw_sim_model.h. */
#ifndef KW_REGFILE_H
#define KW_REGFILE_H

#include <stdint.h>
#include "kw_sim_model.h"

/* One register. A bit in none of the masks is read-only: a 1 written to it is a violation. */
struct kw_regdef {
    uint16_t off;           /* byte offset in the model; a multiple of width */
    uint8_t  width;         /* 1, 2 or 4: the only access width the register takes */
    uint32_t reset;         /* value after reset */
    uint32_t rw;            /* written by the driver and read back */
    uint32_t w1c;           /* cleared by writing 1 */
    uint32_t wo;            /* write-only (strobes, FIFO data): given to on_write, never stored, read as 0 */
    uint32_t rc;            /* cleared by reading */
    uint32_t ign;           /* read-only bits that a read-modify-write may write back: no violation */
};

struct kw_regfile {
    const struct kw_regdef *defs;
    uint32_t ndefs;
    uint32_t *val;                  /* current values: one word per definition, memory of the model */
    const struct kw_sim_env *env;
    void *owner;                    /* the model, for the callbacks */
    /* May be NULL. on_write: after the update; old = stored value before, val = what was written.
     * on_read: returns what the driver sees; val = stored value. */
    void     (*on_write)(struct kw_regfile *f, uint32_t off, uint32_t old, uint32_t val);
    uint32_t (*on_read)(struct kw_regfile *f, uint32_t off, uint32_t val);
    uint32_t nread, nwrite;         /* accepted accesses */
    uint8_t  mode;                  /* KW_REGFILE_* */
};
#define KW_REGFILE_LIVE   0u
#define KW_REGFILE_DEAD   1u        /* power is gone: reads give all ones, writes are ignored */
#define KW_REGFILE_FROZEN 2u        /* stuck: reads give the last values, writes are ignored */

/* val must have ndefs words. Sets every register to its reset value. */
void kw_regfile_init(struct kw_regfile *f, const struct kw_regdef *defs, uint32_t ndefs, uint32_t *val,
                     const struct kw_sim_env *env, void *owner);
void kw_regfile_reset(struct kw_regfile *f);        /* reset values, counters 0, mode LIVE; callbacks stay */

/* The driver's accesses: called from the read and write operations of the model. */
uint32_t kw_regfile_read(struct kw_regfile *f, uint32_t off, uint32_t width);
void     kw_regfile_write(struct kw_regfile *f, uint32_t off, uint32_t width, uint32_t val);

/* The model's own view of a register that exists: no check, no callback, no side effect. */
uint32_t kw_regfile_get(const struct kw_regfile *f, uint32_t off);
void     kw_regfile_set(struct kw_regfile *f, uint32_t off, uint32_t val);

#endif /* KW_REGFILE_H */
