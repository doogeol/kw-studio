/* What the two suites of class i2c share: the simulated bus with its chips, the driver of i2c1, the other controller, and
 * the cases that hold on the kernel stand-in (test_i2c.c) and on the real kernel (test_i2c_kernel.c). */
#ifndef I2C_WORLD_H
#define I2C_WORLD_H

#include <stdio.h>
#include <string.h>
#include <kw/drivers/i2c.h>
#include <kw/dtcfg/xi2c.h>
#include "devicetree_generated.h"
#include "i2c/xi2c.h"
#include "i2c_regdev_model.h"
#include "simclk.h"
#include "xi2c_model.h"
#include "kw_sim_bus.h"

#if KW_CFG_DRIVER_MODULES
#include <kw/dtcfg/i2cbasic.h>
#endif

#ifdef I2C_ON_KERNEL
#include "kw_test_pool.h"
#else
extern int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#endif

#define BUS     (&kw_dev_i2c0)
#define BUS_CLOCK (((const struct xi2c_cfg *)kw_dev_i2c0.cfg)->res.clk.id)    /* its clock at the controller of simclk.c */
#define ADDR    0x2Du                                       /* the chip on the bus, which is also the device pmic */
#define OWN     0x42u                                       /* address of the target role */

extern struct xi2c_model hw;
extern struct i2c_regdev_model chip;
extern uint32_t clockless;                                  /* register accesses of i2c0 while its clock was off */

static inline struct xi2c_data *i2c0_data(void) { return kw_dev_i2c0.data; }

/* Power-on state of the bus: registers of the chip are 0xA0, 0xA1, ... from 0x10 on. Nothing else runs. */
void world_power_on(void);
/* Takes every fault away and clears the wire log; a STOP that is owed stays owed. */
void world_fresh(void);
/* Lets a little time pass: the devices go on and their interrupts are served. Brought by the suite. */
void world_step(void);

/* The other controller. Each returns when it is done: 1 for ACK, 0 for NACK; other_read() the byte. ack: its answer. */
int  other_start(uint32_t addr, int read);
int  other_write(uint32_t byte);
int  other_read(int ack);
void other_stop(void);
/* The same as START, WRITE, READ and STOP above, but the caller goes on at once: other_wait() is the end of it. other_begin()
 * with XI2C_EXT_ERROR breaks an exchange off inside a byte, whatever it waits for. */
void other_begin(enum xi2c_model_ext what, uint32_t arg);
int  other_wait(void);

#if KW_CFG_DRIVER_MODULES
/* The second bus and its loadable driver: at most 8 bytes and 2 messages, no message of length 0, at least 1000 Hz. */
#define BASIC   ((const struct kw_device *)&kw_dev_i2c1)
extern const struct kw_driver i2cbasic_drv;
extern uint32_t i2cbasic_xfers;
#endif

#if KW_CFG_I2C_TARGET
/* A target that keeps a record. It takes and gives one byte at a time. */
struct recorder {
    struct kw_i2c_target tgt;       /* made by recorder_init() */
    char log[128];                  /* "W" "w05" (received) "R" (with the first byte) "r" (next byte asked for); how it ended:
                                     * "P" STOP, "S" repeated START, "E" error, "T" time-out; "!" outside a handler */
    uint8_t reply;                  /* next byte to send, counts up */
    uint8_t refuse_start;           /* refuse the address */
    uint8_t refuse_at;              /* refuse this received byte, counted from 1; 0: none */
    uint8_t received;
    uint8_t out, in;                /* the block */
    uint16_t count;                 /* x->count of the last END */
};
void recorder_init(struct recorder *r, uint32_t addr);
#endif

/* Runs the cases that both suites have. Device i2c0 is ready. */
void i2c_cases(void);

#endif /* I2C_WORLD_H */
