/* The chip that scripts/kwemu simulates: Cortex-M0 cores with an NVIC and the devices of scripts/kwemu/devices.py. Included
 * as <kw_soc.h>, from assembly too: numbers have no suffix. kw/kw_arch.h describes the hooks.
 *
 * Every hook is a macro, so that the kw_soc.h of a derived chip, which starts with #include <emu_m0/kw_soc.h>, can
 * #undef it and define its own. */
#ifndef KW_SOC_EMU_M0_H
#define KW_SOC_EMU_M0_H

#define KW_SOC_CONSOLE_ADDR    0x40000000   /* +0 write a character, +4 write the exit code; more: drivers/serial/kw_emu_console.h */
/* The block of the devicetree node labelled "ipi". Sets without a devicetree have no such fact. */
#ifdef KW_DT_IPI_REG_BASE
#define KW_SOC_SMP_BASE        KW_DT_IPI_REG_BASE
#else
#define KW_SOC_SMP_BASE        0x40001000
#endif
#define KW_SOC_CORE_ID_ADDR    (KW_SOC_SMP_BASE + 0x00)     /* number of the reading core */
#define KW_SOC_NUM_CORES_ADDR  (KW_SOC_SMP_BASE + 0x04)     /* cores of the machine */
#define KW_SOC_IPI_SET_ADDR    (KW_SOC_SMP_BASE + 0x08)     /* write 1 << core: pend the line of the node there */
#define KW_SOC_IPI_ACK_ADDR    (KW_SOC_SMP_BASE + 0x0C)     /* write 1 << core: takes the request back; see below */
#define KW_SOC_SYNCLOCK_ADDR   0x40002000   /* lock cell: a read claims it (1) or fails (0), a write frees it. Only the
                                             * runners of tests/emu/kernel attach it */

/* The clock that all cores share, for the tickless mode, or the tick for KW_CFG_TICK_FROM_SYSTIMER: timer0 of soc.dtsi. An
 * image that uses it needs /chosen/kw,system-timer. */
#define KW_SOC_HAS_SHARED_COUNTER 1

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <kw/systimer.h>
#define kw_soc_clock_start()                kw_systimer_start()
#define kw_soc_clock_ticks()                kw_systimer_ticks()
#define kw_soc_alarm_set(tick)              kw_systimer_alarm_set(tick)

#define EMU_M0_REG(addr) (*(volatile uint32_t *)(addr))

#define kw_soc_core_id()                    EMU_M0_REG(KW_SOC_CORE_ID_ADDR)
#ifdef KW_SOC_EMU_NO_IPI        /* only for a test image: a chip without that unit: its threads stay on core 0 */
#define kw_soc_ipi_send(core)               ((void)(core))
#else
#define kw_soc_ipi_send(core)               ((void)(EMU_M0_REG(KW_SOC_IPI_SET_ADDR) = 1u << (core)))
#endif
#ifdef KW_SOC_EMU_IPI_ACK       /* only for test images: a chip that keeps the request until the handler takes it back */
#define kw_soc_ipi_ack()                    ((void)(EMU_M0_REG(KW_SOC_IPI_ACK_ADDR) = 1u << kw_soc_core_id()))
#else
#define kw_soc_ipi_ack()                    ((void)0)       /* the pending bit of the NVIC clears itself */
#endif
#define kw_soc_synclock_try(cell, core)     ((void)(cell), (void)(core), EMU_M0_REG(KW_SOC_SYNCLOCK_ADDR) != 0u)
#define kw_soc_synclock_release(cell, core) ((void)(cell), (void)(core), (void)(EMU_M0_REG(KW_SOC_SYNCLOCK_ADDR) = 0u))
#endif
#endif /* KW_SOC_EMU_M0_H */
