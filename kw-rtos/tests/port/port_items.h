/* The items of port_conf, one per row of its table (port_conf.c). What each of them proves is said where it is defined.
 * port_conf 테이블(port_conf.c)의 행마다 항목 하나가 있다. 각 항목이 무엇을 입증하는지는 정의한 곳에 설명했다. */
#ifndef PORT_ITEMS_H
#define PORT_ITEMS_H
#include "port.h"

/* port_boot.c
 * port_boot.c의 항목 */
void item_boot_entry(void);
void item_boot_data(void);
void item_boot_bss(void);
void item_boot_stack(void);
void item_boot_vectors(void);
void item_boot_info(void);
void item_boot_regions(void);
void item_time_busy_wait(void);
void item_console_out(void);

/* port_core.c
 * port_core.c의 항목 */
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

/* port_lines.c
 * port_lines.c의 항목 */
void item_irq_mask(void);
void item_irq_nest(void);
void item_irq_enable(void);

/* port_smp.c
 * port_smp.c의 항목 */
void item_smp_online(void);
void item_smp_run(void);
void item_smp_ipi(void);
void item_smp_atomic(void);
void item_smp_spin(void);
void item_smp_mutex(void);
void item_smp_lockstep(void);
void item_smp_migrate(void);
void item_smp_tick(void);

#endif /* PORT_ITEMS_H / PORT_ITEMS_H 헤더 가드 */
