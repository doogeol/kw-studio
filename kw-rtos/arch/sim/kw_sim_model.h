/* Host simulation: the interface between a behavioural model of an IP block and whoever hosts it: the simulated register
 * bus (kw_sim_bus.c) or the instruction simulator (tests/emu), which loads the same object with ctypes. Hence only plain
 * function pointers and fixed-width integers.
 *
 * A model is tests/models/<ip>_model.c. It keeps its state in one object, calls its host through struct kw_sim_env only,
 * never the bus or the kernel by name, and reports every misuse by the driver with violation(). The host makes one call
 * into its models at a time: a model needs no lock. */
#ifndef KW_SIM_MODEL_H
#define KW_SIM_MODEL_H

#include <stdint.h>

/* What a model may ask of its host, from inside its callbacks and its init function. The first argument is always
 * env->host. */
struct kw_sim_env {
    void *host;
    uint64_t (*now_us)(void *host);                                 /* virtual time, microseconds */
    void (*irq_set)(void *host, uint32_t line, int level);          /* drives an interrupt line: 1 high, 0 low */
    /* Memory as the device sees it. 0, or -1 when it may not touch that memory (counted as a violation). */
    int  (*mem_read)(void *host, uint32_t bus_addr, void *buf, uint32_t len);
    int  (*mem_write)(void *host, uint32_t bus_addr, const void *buf, uint32_t len);
    /* The driver broke a rule of the IP (wrote a read-only bit, started while busy ...). */
    void (*violation)(void *host, const char *what, uint32_t a, uint32_t b);
    /* DMA controllers: one access to memory or to a register of another model (only from tick()), and the request lines.
     * Rules and results: kw_sim_bus_master_read() ... kw_sim_req_get() in kw_sim_bus.h. */
    int  (*master_read)(void *host, uint32_t addr, uint32_t width, uint32_t *value);
    int  (*master_write)(void *host, uint32_t addr, uint32_t width, uint32_t value);
    void (*req_set)(void *host, uint32_t req, int level);
    int  (*req_get)(void *host, uint32_t req);
};

/* What the host calls. off: byte offset in the register block; width: 1, 2 or 4 bytes, off a multiple of it. A model
 * without registers, which only other models reach (link below), has neither read nor write. */
struct kw_sim_model_ops {
    uint32_t (*read)(void *model, uint32_t off, uint32_t width);    /* value in the low bits */
    void     (*write)(void *model, uint32_t off, uint32_t width, uint32_t value);
    void     (*tick)(void *model);                                  /* optional: virtual time has advanced */
};

/* How one instance is wired up. Unused members are 0. */
struct kw_sim_model_cfg {
    uint32_t irq[4];                /* interrupt lines */
    uint32_t param[8];              /* model specific */
    void    *link[2];               /* objects of other models, e.g. the card behind a host controller; they exist already */
};

/* One per model, exported as <name>_model_desc. */
struct kw_sim_model_desc {
    const char *name;
    uint32_t size;                  /* bytes of one model object */
    const struct kw_sim_model_ops *ops;     /* NULL: neither registers nor a tick */
    /* Power-on state of `size` bytes at model, whatever they held. env must stay valid, cfg only during the call. */
    void (*init)(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
};

#endif /* KW_SIM_MODEL_H */
