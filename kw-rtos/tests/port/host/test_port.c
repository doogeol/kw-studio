/* The items of port_conf on the simulated cores. What a host cannot say anything about is skipped, by name.
 * 가상 코어에서 port_conf 항목을 실행한다. 호스트로 판정할 수 없는 항목은 이름을 지정해 건너뛴다. */
#include "port_host.h"
#include "kw_test.h"

#define NOT_HERE "boot.stack:2 boot.regions:2 time.busy_wait:2 tick.rate:2 ctx.stack:2 fault.report:2 time.clock:2 "
#define OPTIONS  "ctx.fpu:1 fault.stack:1 "
#if KW_CFG_TICKLESS
#define TICKLESS ""
#else
#define TICKLESS "tick.tickless:1 "
#endif
#if NCORES == 1
#define CORES "smp.online:2 smp.run:2 smp.ipi:2 smp.atomic:2 smp.spin:2 smp.mutex:2 smp.lockstep:2 smp.migrate:2 smp.tick:2 "
#else
#define CORES ""
#endif
#if PORT_HAVE_LINES
#define LINES ""
#else
#define LINES "irq.mask:4 irq.nest:4 irq.enable:4 "
#endif

void kw_test_boot(void) { CHECK(kw_dev_init(0) == 0); }
void kw_test_area_init(void) { CHECK(kw_dev_init(1) == 0); }

static void test_items(void)
{
    host_run(1, 0, NULL);
    host_expect(NOT_HERE OPTIONS TICKLESS CORES LINES);
    CHECK(host.resets == 0u && host.end[0] == '3');
}

/* The information block is that of a start; one that makes no sense is found, and no block is no failure.
 * 기동 시의 정보 블록이다. 내용이 맞지 않으면 잡아내며 블록이 없는 것 자체는 실패가 아니다. */
static void test_block(void)
{
    host_info.fw_slot = 1;
    host_run(1, 0, NULL);
    CHECK(host_result("boot.info", NULL) == 'f' && host.end[0] == '0' && host.ended == 1u);
    host_info.fw_slot = 0;
    host_info.version = 0;
    host_run(1, 0, NULL);
    host_expect("boot.info:2 " NOT_HERE OPTIONS TICKLESS CORES LINES);
}

KW_TESTS_BEGIN
    KW_TEST(test_items)
    KW_TEST(test_block)
KW_TESTS_END
