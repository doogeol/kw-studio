/* kw-rom: access to registers and RAM, and the number of turns that a wait makes.
 *
 * In the host tests (KW_HOST_TEST) every access is a call of the harness, tests/harness/bus.c: registers go to models of the
 * devices, RAM addresses to arrays. */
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

/* Bounds are counted polls. One millisecond = the polls the fastest poll loop can make at the reset clock,
 * so a bound never ends before its nominal time; a slower clock or bus only lengthens it. The delay loop is
 * counted in the same way with KW_DT_LOOP_CYCLES. */
#define KW_POLLS_PER_MS ((KW_DT_RESET_HZ / 1000u + KW_DT_POLL_CYCLES - 1u) / KW_DT_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_DT_RESET_HZ / 1000u + KW_DT_LOOP_CYCLES - 1u) / KW_DT_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)
#endif
