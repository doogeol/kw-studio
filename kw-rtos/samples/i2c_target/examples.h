/* The examples of samples/i2c_target: what another I2C controller can do to this system. Each has a start function, which
 * returns KW_OK or the error of kw_i2c_map_bind() or kw_i2c_target_register(), and a stop function. A controller has only a few
 * own addresses (KW_CFG_I2C_TARGET_SLOTS), so nobody starts all of them on one. */
#ifndef I2C_EXAMPLES_H
#define I2C_EXAMPLES_H

#include <kw/drivers/i2c_map.h>

/* Creates the threads and queues of all examples: once, before any of them starts. prio: priority of the threads. KW_OK or the
 * error of kw_thread_create(). Boot or thread. */
int  examples_init(uint8_t prio);

/* E1: a register map with sub-addresses of 1 byte, on the addresses 0x48 and 0x49. */
int  e1_start(const struct kw_device *bus);
void e1_stop(void);
void e1_set_status(uint16_t v);         /* a thread changes a value of 2 bytes in one piece */
/* E2: 4 KiB behind sub-addresses of 2 bytes, on 0x50: one event for a write, however long. */
int  e2_start(const struct kw_device *bus);
void e2_stop(void);
/* E3: frames [command][count][data ...][sum] that start and stop a thread or give it a job, on 0x60.
 * E4: an emergency command in the same map: it acts inside the interrupt handler, before its byte is acknowledged. */
int  e3_start(const struct kw_device *bus);
void e3_stop(void);
/* E5: 8 channels of 16 bytes that a thread measures while the clock is held, on 0x61. */
int  e5_start(const struct kw_device *bus);
void e5_stop(void);
/* E6: a thread waits for a write to one sub-address of the map of E1 that is in no table, for `timeout` ticks. Returns the
 * byte, or the error of kw_sem_take(). Thread. */
int  e6_wait(uint32_t timeout);
/* E7: no sub-address at all: a stream of bytes on 0x62, read by a handler of our own into a ring. */
int  e7_start(const struct kw_device *bus);
void e7_stop(void);

/* What has happened, for a test or a debugger. */
struct examples_seen {
    uint32_t ctrl, limits, buffers;     /* E1, E2: events that a thread has got */
    uint32_t work, jobs, job_sum;       /* E3: rounds of the worker, jobs done, sum of their bytes */
    uint32_t emergencies;               /* E4 */
    uint32_t measured, late;            /* E5: answers in time, answers that came too late */
    uint32_t bytes, frames, lost;       /* E7 */
};
extern volatile struct examples_seen seen;
extern uint8_t  e1_ctrl;
extern uint32_t e1_limit[4];
extern uint8_t  e2_buf[4096];
extern uint16_t e3_speed;
extern volatile uint32_t e4_outputs;    /* stands for the register that switches the outputs of the product */
extern struct kw_i2c_port e1_a, e1_b, e2_port, e3_port, e5_port;
extern const struct kw_i2c_map e1_map;

#endif /* I2C_EXAMPLES_H */
