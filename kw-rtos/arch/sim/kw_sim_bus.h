/* Host simulation: register bus, interrupt controller, virtual time and the memory that devices see. A test places
 * models (kw_sim_model.h) at the register addresses of its devicetree, runs the driver and ends with
 * CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0).
 *
 * The bus also defines the functions of kw/drv_arch.h (but not kw_soc_irq()) and of kw/dma_map.h: it is the interrupt
 * controller, the delay timer and the device-visible memory of the simulated chip. It runs no handler itself: whoever
 * simulates the CPU (kernel port or tests/harness/kw_stub_kernel.c) takes interrupts with kw_sim_irq_next().
 *
 * Unless a comment says otherwise a function may be called from any host thread and from the hooks, but not from a model
 * callback: a model talks to the bus through its struct kw_sim_env. */
#ifndef KW_SIM_BUS_H
#define KW_SIM_BUS_H

#include <stdint.h>
#include "kw_sim_model.h"

/* One address range. The object belongs to the test and must stay alive. */
struct kw_sim_region {
    uintptr_t base;                 /* bus address, e.g. KW_DT_UART0_REG_BASE */
    uint32_t size;                  /* bytes; not 0 */
    const struct kw_sim_model_ops *ops;     /* read and write are needed, tick may be NULL */
    void *model;                    /* first argument of the operations */
    const char *name;               /* for messages */
};

/* Power-on state of everything: no region, no mapping, time 0, all lines low and disabled, hooks and counters cleared.
 * Call it at the start of every test, while no other host thread uses the bus. */
void kw_sim_bus_reset(void);
/* Places a model on the bus. KW_OK; KW_EEXIST: overlaps a region or the window of DMA addresses (0x80000000 to
 * 0x8FFFFFFF); KW_ENOMEM: more than 32 regions; KW_EINVAL: r, its operations or its size are missing. */
int  kw_sim_bus_map(const struct kw_sim_region *r);
/* The environment to give to the init function of a model that this bus hosts. */
extern const struct kw_sim_env kw_sim_host_env;

/* Runs fn(arg) as the bus runs the callback of a model: no other access or step of time is under way. Then, as after a
 * register access, "interrupts may be pending now". For the far end of a model, bytes that arrive on a wire for example,
 * while other threads use the bus. fn calls functions of models only, not the bus. */
void kw_sim_bus_call(void (*fn)(void *arg), void *arg);

/* ---- rule violations ---- */
/* Number of broken rules since the reset: an unmapped address, an access across the end of a region, a bad width or
 * alignment (such a read gives all ones); DMA mapping errors; a device that touches memory not mapped for it; an
 * interrupt storm; whatever a model reports. A test that provokes one sets it back. */
extern uint32_t kw_sim_violations;
/* Text of the last violation with its two numbers, the count of accesses and the time; "" if there was none. Valid until
 * the next violation. */
const char *kw_sim_last_violation(void);
/* Counts a violation. what: constant text; a, b: two numbers for the message. */
void kw_sim_violation(const char *what, uintptr_t a, uint32_t b);

/* ---- virtual time ---- */
/* Microseconds since the reset. Time stands still except in kw_sim_time_advance(). */
uint64_t kw_sim_time_us(void);
/* Lets `us` microseconds pass in one step: tick() of every model in the order of kw_sim_bus_map(), then the interrupt
 * poll. kw_arch_busy_wait(us), and with it every delay of a driver and kw_busy_wait(), is this call: nothing sleeps. */
void kw_sim_time_advance(uint32_t us);

/* ---- interrupt controller model ---- */
/* 64 lines, all disabled after a reset; kw_arch_irq_enable() and _disable() of kw/drv_arch.h switch them. A line is
 * pending while a model drives its level high, and after kw_sim_irq_raise() until it has been delivered once. */

/* Latches line (0 to 63; another one is a violation). Never runs a handler. */
void kw_sim_irq_raise(uint32_t line);
/* The level that the model drives, 0 or 1; the latch does not count. 0 for a line that does not exist. */
int  kw_sim_irq_level(uint32_t line);
/* Returns the lowest line that is enabled and pending and clears its latch, or -1. Whoever simulates the CPU calls it
 * wherever the interrupt core can take an interrupt, and runs kw_irq_dispatch(line) in interrupt context until it
 * returns -1; until the next call the handler of the returned line counts as running (kw_arch_irq_sync() waits for it).
 * An interrupt storm, a violation that disables the line: the line would be returned for the 1001st time without its
 * level having been low and without a new kw_sim_irq_raise() of it in between. */
int  kw_sim_irq_next(void);
/* Sets the function that the bus calls, without any lock, after every register access, step of time and enable of a line:
 * "interrupts may be pending now". NULL, as after a reset: none. */
void kw_sim_bus_set_irq_poll(void (*poll)(void));

/* ---- bus masters: what a DMA controller model may do ---- */
/* One access of a model to the bus. Only from its tick(), never from read() or write(): a transfer is noted there and
 * done later. env: ignored, any value. addr: inside a live DMA mapping of the right direction, or a register of ANOTHER
 * model; that model must not master the bus itself while it is reached this way. width: 1, 2 or 4 bytes. Does not count
 * as an access of the CPU. KW_OK, or KW_EINVAL after a violation; *value is then 0. */
int  kw_sim_bus_master_read(void *env, uint32_t addr, uint32_t width, uint32_t *value);
int  kw_sim_bus_master_write(void *env, uint32_t addr, uint32_t width, uint32_t value);
/* Request lines from a peripheral to a DMA controller: 64 levels, low after a reset. env: ignored. Called by models and
 * by a test while nothing else runs: they take no lock. A line that does not exist: a violation, and reads 0. */
void kw_sim_req_set(void *env, uint32_t req, int level);
int  kw_sim_req_get(void *env, uint32_t req);

/* ---- observing and disturbing ---- */
/* Register accesses of the CPU since the reset, refused ones included. */
uint64_t kw_sim_access_count(void);
/* Calls fn(arg) once, right after the n-th register access from now (n >= 1), without any lock: a fault at an exact
 * place. A second call replaces the first one. */
void kw_sim_at_access(uint64_t n, void (*fn)(void *arg), void *arg);
/* Calls fn after every register access of the CPU, without any lock. value: read or written; is_write: 0 or 1. NULL: off. */
void kw_sim_watch(void (*fn)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write), void *arg);
/* Prints the last 64 register accesses to stderr, oldest first. For a debugger or a failed test: takes no lock. */
void kw_sim_trace_dump(void);
/* Number of kw_dma_map() calls whose kw_dma_unmap() has not come yet. */
uint32_t kw_sim_dma_live(void);

/* ---- which host memory a device may touch, for tests of the guards ---- */
/* The host's own kw_dt_ram[] is of no use for host addresses. A row: one RAM that a bus master reaches. */
struct kw_sim_ram { uintptr_t base; uint32_t size; };
/* From now on kw_dma_map() and kw_dma_ram_ok() know these n RAMs and no other memory. The rows stay the caller's and stay as
 * they are. n = 0, as after a reset: all host memory. */
void kw_sim_dma_ram(const struct kw_sim_ram *rows, uint32_t n);
/* Where the load image of the running firmware lies, first byte and behind the last one: no device writes there. NULL, NULL, as
 * after a reset: nowhere. */
void kw_sim_dma_code(const void *start, const void *end);
/* 1: kw_dma_ram_ok() says yes to any address, until the next reset: for a test that looks at the descriptors of invented addresses and
 * lets no transfer run. */
void kw_sim_dma_any(int on);

#endif /* KW_SIM_BUS_H */
