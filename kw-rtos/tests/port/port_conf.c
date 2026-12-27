/* The table of port_conf: levels 1 to 3 of a port.
 * 포트의 레벨 1~3을 검사하는 port_conf 테이블이다. */
#include "port_items.h"

const struct port_test port_tests[] = {
    PORT_TEST(1, "boot.entry", item_boot_entry),
    PORT_TEST(1, "boot.data", item_boot_data),
    PORT_TEST(1, "boot.bss", item_boot_bss),
    PORT_TEST(1, "boot.stack", item_boot_stack),
    PORT_TEST(1, "boot.vectors", item_boot_vectors),
    PORT_TEST(1, "boot.info", item_boot_info),
    PORT_TEST(1, "boot.regions", item_boot_regions),
    PORT_TEST(1, "time.busy_wait", item_time_busy_wait),
    PORT_TEST(1, "console.out", item_console_out),
    PORT_TEST(2, "tick.rate", item_tick_rate),
    PORT_TEST(2, "tick.tickless", item_tick_tickless),
    PORT_TEST(2, "irq.mask", item_irq_mask),
    PORT_TEST(2, "irq.nest", item_irq_nest),
    PORT_TEST(2, "irq.enable", item_irq_enable),
    PORT_TEST(2, "ctx.callee", item_ctx_callee),
    PORT_TEST(2, "ctx.fpu", item_ctx_fpu),
    PORT_TEST(2, "ctx.stack", item_ctx_stack),
    PORT_TEST(2, "sync.basic", item_sync_basic),
    PORT_TEST(2, "idle.wake", item_idle_wake),
    PORT_TEST(2, "atomic.one", item_atomic_one),
    PORT_TEST(2, "fault.report", item_fault_report),
    PORT_TEST(2, "fault.stack", item_fault_stack),
    PORT_TEST(2, "time.clock", item_time_clock),
    PORT_TEST(3, "smp.online", item_smp_online),
    PORT_TEST(3, "smp.run", item_smp_run),
    PORT_TEST(3, "smp.ipi", item_smp_ipi),
    PORT_TEST(3, "smp.atomic", item_smp_atomic),
    PORT_TEST(3, "smp.spin", item_smp_spin),
    PORT_TEST(3, "smp.mutex", item_smp_mutex),
    PORT_TEST(3, "smp.lockstep", item_smp_lockstep),
    PORT_TEST(3, "smp.migrate", item_smp_migrate),
    PORT_TEST(3, "smp.tick", item_smp_tick),
};
const unsigned port_num_tests = sizeof port_tests / sizeof port_tests[0];
_Static_assert(sizeof port_tests / sizeof port_tests[0] <= PORT_MAX_TESTS, "raise PORT_MAX_TESTS");
