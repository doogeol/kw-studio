/* kw-rtos counters: named event counters of drivers and applications, without registration (KW_CFG_COUNTERS).
 *
 *     KW_COUNTER(uart_overrun);                at file scope
 *     KW_COUNT(uart_overrun);                  in code
 *
 * The words lie together in one section that the command status prints; a tool finds the name in the ELF file. */
#ifndef KW_COUNTERS_H
#define KW_COUNTERS_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/* KW_COUNTER(name): defines a counter of this file, 4 bytes of RAM, 0 at the start. At file scope.
 * KW_COUNT(name): adds 1. Not atomic: a count may be lost between cores, or between a thread and a handler. Any context,
 * fault handlers included.
 * Without KW_CFG_COUNTERS neither leaves anything in the image. */
#if KW_CFG_COUNTERS
#if KW_CFG_SIM_BUS                  /* the object format of a host may have no such section names: a plain word */
#define KW_COUNTER(name) static uint32_t name
#else
#define KW_COUNTER(name) static uint32_t name __attribute__((section(".bss.kw_cnt." #name), used))
#endif
#define KW_COUNT(name)   ((void)(name)++)
/* All counters of the image, [start, end): symbols of the linker script. */
extern uint32_t __kw_cnt_start[], __kw_cnt_end[];
#else
#define KW_COUNTER(name) _Static_assert(1, #name)
#define KW_COUNT(name)   ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_COUNTERS_H */
