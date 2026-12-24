/* kw-bl1: access to registers and RAM by address, and the length of a poll loop.
 *
 * With KW_HOST_TEST the code runs on the build machine: registers go to the models of the devices, RAM to arrays
 * (tests/harness/bus.c). */
#ifndef KW_REG_H
#define KW_REG_H
#include <stdint.h>
#include <devicetree_facts.h>

#ifdef KW_HOST_TEST
uint32_t host_rd(uint32_t addr, uint32_t size);
void     host_wr(uint32_t addr, uint32_t size, uint32_t val);
void    *host_ram(uint32_t addr);
#define rd32(a)    host_rd((a), 4)
#define rd16(a)    host_rd((a), 2)
#define rd8(a)     host_rd((a), 1)
#define wr32(a, v) host_wr((a), 4, (v))
#define wr16(a, v) host_wr((a), 2, (v))
#define wr8(a, v)  host_wr((a), 1, (v))
#define ram_ptr(a) host_ram(a)
#else
#define rd32(a)    (*(volatile uint32_t *)(a))
#define rd16(a)    (*(volatile uint16_t *)(a))
#define rd8(a)     (*(volatile uint8_t *)(a))
#define wr32(a, v) ((void)(*(volatile uint32_t *)(a) = (v)))
#define wr16(a, v) ((void)(*(volatile uint16_t *)(a) = (uint16_t)(v)))
#define wr8(a, v)  ((void)(*(volatile uint8_t *)(a) = (uint8_t)(v)))
#define ram_ptr(a) ((void *)(a))
#endif

/* Bounds are counted polls: one millisecond = the polls the fastest poll loop can make at the highest clock
 * BL1 runs with, so a bound never ends before its nominal time. */
#define KW_POLLS_PER_MS ((KW_DT_CLOCK_HZ / 1000u + KW_DT_POLL_CYCLES - 1u) / KW_DT_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_DT_CLOCK_HZ / 1000u + KW_DT_LOOP_CYCLES - 1u) / KW_DT_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)
#endif
