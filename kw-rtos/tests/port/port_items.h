/* The items of port_conf, one per row of its table (port_conf.c). What each of them proves is said where it is defined. */
#ifndef PORT_ITEMS_H
#define PORT_ITEMS_H
#include "port.h"

/* port_boot.c */
void item_boot_entry(void);
void item_boot_data(void);
void item_boot_bss(void);
void item_boot_stack(void);
void item_boot_vectors(void);
void item_boot_info(void);
void item_boot_regions(void);
void item_time_busy_wait(void);
void item_console_out(void);

/* port_core.c */
void item_tick_rate(void);
void item_tick_tickless(void);
void item_time_clock(void);
void item_ctx_callee(void);
void item_ctx_fpu(void);
void item_ctx_stack(void);
void item_sync_basic(void);
void item_idle_wake(void);
void item_atomic_one(void);
void item_fault_report(void);
void item_fault_stack(void);

/* port_lines.c */
void item_irq_mask(void);
void item_irq_nest(void);
void item_irq_enable(void);

/* port_smp.c */
void item_smp_online(void);
void item_smp_run(void);
void item_smp_ipi(void);
void item_smp_atomic(void);
void item_smp_spin(void);
void item_smp_mutex(void);
void item_smp_lockstep(void);
void item_smp_migrate(void);
void item_smp_tick(void);

#endif /* PORT_ITEMS_H */
