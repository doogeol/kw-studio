/* Behavioural model of the invented I2C controller "kw,placeholder-i2c" and of the bus behind it.
 *
 * The bus has up to four targets (struct i2c_target) and one more controller, which the test drives: it holds the bus,
 * wins it, or talks to the target role of the IP. Commands last as long as CLKDIV says. The model reports as a violation
 * what the IP or the I2C bus does not allow: a command while one is running, a START on the bus of another controller, a
 * STOP behind a byte that was answered with ACK, a clock line let go before the byte to send is there, and so on. */
#ifndef XI2C_MODEL_H
#define XI2C_MODEL_H

#include "kw_regfile.h"

/* One target on the bus: the first member of its model, which the bus calls. */
struct i2c_target {
    int     (*start)(struct i2c_target *t, uint8_t addr, int read); /* START or repeated START with this 7-bit address.
                                                                     * 1 = the target takes it (ACK), 0 = it is not meant */
    int     (*write)(struct i2c_target *t, uint8_t byte);           /* 1 = ACK, 0 = NACK */
    uint8_t (*read)(struct i2c_target *t);                          /* the next byte of the target */
    void    (*stop)(struct i2c_target *t);                          /* STOP */
    uint32_t stretch_us;                                            /* it holds SCL this long in every byte */
};

enum xi2c_model_ext { XI2C_EXT_NONE, XI2C_EXT_START, XI2C_EXT_WRITE, XI2C_EXT_READ, XI2C_EXT_STOP, XI2C_EXT_ERROR };

struct xi2c_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[11];
    uint32_t line, clk_hz;
    struct i2c_target *target[4];
    /* the engine */
    uint32_t cmd;                       /* running command, 0: none */
    uint64_t done_ns;
    uint32_t bytes;                     /* sent or received since the last START that was not a repeated one */
    uint8_t nack, reading, last_acked;  /* last_acked: a byte was read and answered with ACK */
    uint8_t aborted;                    /* since the last START or STOP */
    /* the bus */
    uint8_t owner;                      /* 0 free, 1 the IP, 2 the other controller */
    uint8_t busy;                       /* between START and STOP */
    uint8_t seen_busy;                  /* what the last read of STATUS has said about it */
    struct i2c_target *selected;
    uint64_t scl_until_ns;              /* somebody holds SCL low until then */
    uint32_t sda_pulses;                /* clock pulses until a target lets go of SDA; ~0: never */
    /* faults to come */
    uint32_t arb_at, hold_at, hold_us;  /* arb_at, hold_at: byte number + 1, 0: none */
    /* target role */
    uint8_t matched;                    /* an exchange with us is running */
    uint8_t t_read, t_addr, t_rx, t_tx, t_ack;
    uint8_t t_loaded;                   /* TDATA holds a byte that was not sent */
    uint32_t t_info;                    /* T_RSA, T_GC, slot and address of T_ADDR; T_DROP */
    uint32_t late_us;                   /* the other controller does not wait for the clock line longer than this; 0: for ever */
    uint64_t ext_ns;                    /* its command waits since then */
    uint8_t prefetch;                   /* the next byte is asked for before the one that goes out is acknowledged */
    uint8_t auto_ack;                   /* the own address is acknowledged whatever TACK says */
    uint8_t wake;                       /* output: the wake-up request of the chip */
    uint32_t ext, ext_arg, ext_begun;   /* the command of the other controller */
    int ext_result;
    /* what the test looks at */
    uint32_t starts, stops, aborts;
    uint64_t stop_us;                   /* time of the last STOP command */
    uint32_t log_len;
    char log[2048];
};
extern const struct kw_sim_model_ops xi2c_model_ops;
extern const struct kw_sim_model_desc xi2c_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: input clock in Hz; cfg->link[]: up to two targets. */
void xi2c_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts one more target on the bus. */
void xi2c_model_attach(struct xi2c_model *m, struct i2c_target *t);

/* What went over the wires since the last clear, as text: "S" START, "R" repeated START, two hexadecimal digits per byte
 * with "+" for ACK and "-" for NACK, "P" STOP, "A" arbitration lost, "!" ABORT, "C" nine clock pulses. */
const char *xi2c_model_log(const struct xi2c_model *m);
void xi2c_model_log_clear(struct xi2c_model *m);
/* One period of SCL in nanoseconds. */
uint32_t xi2c_model_scl_ns(const struct xi2c_model *m);

/* Faults. Byte 0 is the address byte behind the START; those behind a repeated START count, too. */
void xi2c_model_lose_at(struct xi2c_model *m, uint32_t byte);           /* another controller wins the bus in this byte */
void xi2c_model_hold_at(struct xi2c_model *m, uint32_t byte, uint32_t us);  /* SCL is held low from this byte on */
void xi2c_model_hold_scl(struct xi2c_model *m, uint32_t us);            /* from now on; 0: let go; ~0: for ever */
void xi2c_model_hold_sda(struct xi2c_model *m, uint32_t pulses);        /* a target holds SDA; ~0: for ever, 0: let go */
void xi2c_model_bus_busy(struct xi2c_model *m, int busy);               /* another controller has the bus, or leaves it */
void xi2c_model_kill(void *model);      /* power is gone: reads give all ones, writes are ignored */
void xi2c_model_freeze(void *model);    /* stuck: nothing changes any more */

/* The other controller talks to the target role. A command begins here and is done in a tick of the model; it waits as long
 * as the IP holds SCL, for late_us at most: then the byte is lost, which the IP sees as an error of the bus. arg: START:
 * address << 1 | read; WRITE: the byte; READ: 1 = answer with ACK. ERROR: START or STOP inside a byte, also while the IP holds
 * SCL. One at a time, but ERROR may take the place of one that waits. A START waits for a free
 * bus; one that begins while the engine of the IP sends its first address wins the bus. */
void xi2c_model_ext_begin(struct xi2c_model *m, enum xi2c_model_ext what, uint32_t arg);
/* 1 when it is done: *result is 1 for ACK and 0 for NACK, for READ the byte. */
int  xi2c_model_ext_done(const struct xi2c_model *m, int *result);

#endif /* XI2C_MODEL_H */
