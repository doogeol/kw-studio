/* The examples of samples/i2c_target: what another I2C controller can do to this system, from a register without a line
 * of code to commands that no table could describe. Each address has a start function, which returns KW_OK or the error
 * of kw_i2c_port_bind(), kw_i2c_port_attach() or kw_i2c_target_register(), and a stop function. A controller has only a
 * few own addresses (KW_CFG_I2C_TARGET_SLOTS), so nobody starts all of them on one. */
#ifndef I2C_EXAMPLES_H
#define I2C_EXAMPLES_H

#include <kw/drivers/i2c_map.h>

/* Creates the threads and queues of all examples: once, before any of them starts. prio: priority of the threads. KW_OK
 * or the error of kw_thread_create(). Boot or thread. */
int  examples_init(uint8_t prio);

/* The device: four functions of it on 0x48, the last of them on the alert address 0x0C as well.
 *   registers   0x00 identity, 0x02 limit, 0x04 status, 0x10 to 0x1F calibration, 0x20 control, all without a function of ours;
 *               0x30 | LEN | PARA[2] | DATA[LEN - 2] goes to a thread as a whole
 *   vendor      0x5A | key[4]: refused at the first wrong byte. 0x40 | op | arguments | block | CRC: op says how many arguments
 *               follow, and the last of them how long the block is
 *   download    0xD0 | size[4], 0xD1 | number | data ..., 0xD2: a state over many frames, and pages that a thread programs
 *               while the clock is held
 *   queue       a read without a sub-address gives the next events, another answer every time; on 0x0C it says who has called */
int  device_start(const struct kw_device *bus);
void device_stop(void);
void device_set_status(uint16_t v);     /* a thread changes a value of 2 bytes in one piece */
void device_event(uint8_t e);           /* a thread puts an event (not 0) into the queue and raises the alert. One thread */
/* A sub-address for a while: a thread waits up to `timeout` ticks for a write to 0x80, which is in no table. Returns the
 * byte, or the error of kw_sem_take(). Thread. */
int  device_wait(uint32_t timeout);

/* 4 KiB behind sub-addresses of 2 bytes, on 0x50: straight into the memory, with one event for a write however long. */
int  buffer_start(const struct kw_device *bus);
void buffer_stop(void);

/* Frames [command][count][data ...][sum] that start and stop a thread or give it a job, on 0x60, and an emergency
 * command that acts inside the interrupt handler before its byte is acknowledged. */
int  control_start(const struct kw_device *bus);
void control_stop(void);

/* 8 channels of 16 bytes that a thread measures while the clock is held, on 0x61. */
int  meter_start(const struct kw_device *bus);
void meter_stop(void);

/* No frames at all: a stream of bytes on 0x62, read by a handler of the target role into a ring. */
int  stream_start(const struct kw_device *bus);
void stream_stop(void);

#define IMAGE_MAX 256u                  /* bytes of a download */

/* What has happened, for a test or a debugger. */
struct examples_seen {
    uint32_t limits, ctrl, commands, command_sum;   /* registers: events that a thread has got; bytes of the commands */
    uint32_t vendor, vendor_op, vendor_block;       /* vendor commands done; the last one */
    uint32_t pages, images;             /* download */
    uint32_t buffers;                   /* buffer: writes */
    uint32_t work, jobs, job_sum;       /* control: rounds of the worker, jobs done, sum of their bytes */
    uint32_t emergencies;
    uint32_t measured, late;            /* meter: answers in time, answers that came too late */
    uint32_t bytes, frames, lost;       /* stream */
};
extern volatile struct examples_seen seen;
extern uint16_t dev_limit;
extern uint8_t  dev_ctrl, dev_cal[16];
extern volatile uint8_t dev_unlocked;
extern uint8_t  dl_image[IMAGE_MAX];    /* stands for the flash */
extern uint8_t  buffer_mem[4096];
extern uint16_t control_speed;
extern volatile uint32_t outputs;       /* stands for the register that switches the outputs of the product */
extern struct kw_i2c_port dev_port, alert_port, buffer_port, control_port, meter_port;

#endif /* I2C_EXAMPLES_H */
