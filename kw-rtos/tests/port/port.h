/* The conformance images of a port. An item is a function without arguments that calls PORT_CHECK() and returns; the table of an
 * image names them in the order in which they run:
 *
 *     static void item_time(void) { PORT_CHECK(kw_arch_time_us() != 0u); }
 *     const struct port_test port_tests[] = { PORT_TEST(1, "time.example", item_time) };
 *
 * port_main.c runs them one after the other in a thread of their own and prints one line "$KT,<level>,<result>,<code>,"<name>""
 * for each. Names and levels are those of the list "tests" of scripts/kwcli/data/port_contract.json.
 * 포트 적합성 이미지다. 항목은 인수 없이 PORT_CHECK()를 호출한 뒤 반환하는 함수다. 이미지 테이블에 실행 순서대로 등록한다. 위
 * 예에서 item_time은 kw_arch_time_us() != 0u를 검사하며 port_tests[]에 PORT_TEST(1, "time.example", item_time)으로 등록된다.
 * port_main.c가 각 항목을 별도 스레드에서 차례로 실행하고 항목마다 "$KT,<level>,<result>,<code>,\"<name>\"" 한 줄을 출력한다.
 * 이름과 레벨은 scripts/kwcli/data/port_contract.json의 "tests" 목록을 따른다. */
#ifndef PORT_H
#define PORT_H
#include "devicetree_generated.h"
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/device.h>

struct port_test {
    const char *name;
    void (*fn)(void);
    uint8_t level;                      /* port level: 1 boots, 2 one core, 3 all cores, 4 drivers
                                         * 포트 레벨은 1이 부팅, 2가 코어 하나, 3이 모든 코어, 4가 드라이버다. */
};
#define PORT_TEST(level, name, fn) { name, fn, level }

/* The table of the image, in rising order of the levels, and its length.
 * 레벨 오름차순으로 정렬한 이미지 테이블과 그 길이다. */
extern const struct port_test port_tests[];
extern const unsigned port_num_tests;
#define PORT_MAX_TESTS 40u              /* rows for which the record that survives a reset has room
                                         * 리셋 후에도 남는 기록이 저장할 수 있는 행 수 */

/* Codes of a skipped item, field <code> of its line.
 * 건너뛴 항목의 코드다. 출력 줄의 <code> 필드에 들어간다. */
#define PORT_SKIP_OPTION   1u           /* an option of the image is off / 이미지의 옵션이 꺼져 있다. */
#define PORT_SKIP_HARDWARE 2u           /* this chip or board has no such thing / 이 칩이나 보드에는 해당 기능이 없다. */
#define PORT_SKIP_OPERATOR 3u           /* somebody has to allow it or to help / 누군가의 허용이나 도움이 필요하다. */
#define PORT_SKIP_FIXTURE  4u           /* port_fixture.h or port_fixture.dtsi of the board does not say what to use
                                         * 보드의 port_fixture.h나 port_fixture.dtsi에 사용할 대상이 지정되지 않았다. */

/* Records the line of the first check that fails, field <code> of the line of the item; the item goes on. Any context.
 * 처음 실패한 검사의 줄 번호를 항목 출력의 <code> 필드에 기록하고 계속 실행한다. 모든 문맥에서 호출할 수 있다. */
#define PORT_CHECK(cond) do { if (!(cond)) port_fail(__LINE__); } while (0)
/* The same, and leaves the item: for a condition without which the rest makes no sense. Thread of the item.
 * 위처럼 기록한 뒤 항목을 끝낸다. 나머지 검사를 진행하려면 반드시 충족해야 하는 조건에 쓴다. 항목 스레드에서 호출한다. */
#define PORT_NEED(cond) do { if (!(cond)) { port_fail(__LINE__); return; } } while (0)
/* Leaves the item as skipped. Thread of the item, before the first check.
 * 항목을 건너뛴 것으로 처리하고 끝낸다. 첫 검사 전에 항목 스레드에서 호출한다. */
#define PORT_SKIP(code) do { port_skip(code); return; } while (0)
void port_fail(uint32_t line);
void port_skip(uint32_t code);

/* What a wait may last longer than it should, in ticks. The host gives its simulated cores time when it likes.
 * 예상보다 더 기다려도 되는 시간(틱)이다. 호스트가 가상 코어에 언제 실행 시간을 줄지는 일정하지 않다. */
#if KW_CFG_SIM_BUS
#define PORT_LATE 5000u
#else
#define PORT_LATE 2u
#endif

/* ---- threads of an item ------------------------------------------------------------------------------
 * ---- 항목의 스레드 */
#define PORT_HELPERS    (KW_CFG_NUM_CORES > 1 ? KW_CFG_NUM_CORES : 2)
#define PORT_STACK      768u            /* bytes / 바이트 수 */
#define PORT_PRIO_HIGH  2u              /* more urgent than the item / 항목보다 우선순위가 높다. */
#define PORT_PRIO_ITEM  3u
#define PORT_PRIO_LOW   4u
/* Starts helper `n` of the item, 0 .. PORT_HELPERS - 1, which runs fn(arg). affinity: mask of cores or KW_AFFINITY_ANY. What
 * is left of it when the item returns is ended. Returns the thread. Thread of the item.
 * 항목의 n번 도우미(0~PORT_HELPERS - 1)를 시작해 fn(arg)를 실행한다. affinity는 코어 마스크 또는 KW_AFFINITY_ANY다. 항목이
 * 반환할 때 남아 있으면 종료한다. 스레드를 반환한다. 항목 스레드에서 호출한다. */
kw_thread_t *port_spawn(uint32_t n, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity);
/* Waits until every helper that was started has ended. 1: they have; 0: not within `ticks`. Thread of the item.
 * 시작한 모든 도우미가 끝날 때까지 기다린다. 모두 끝나면 1, ticks 안에 끝나지 않으면 0을 반환한다. 항목 스레드에서 호출한다. */
int port_join(uint32_t ticks);

/* ---- items that reset the chip -----------------------------------------------------------------------
 * ---- 칩을 리셋하는 항목 */
/* 0: the item runs for the first time; 1: the reset that it asked for with port_before_reset() has happened. An item that
 * resets the chip begins with
 *     if (port_phase() == 0u) { if (!port_before_reset()) return;  ... reset ...; }
 * Thread of the item.
 * 0이면 이 항목을 처음 실행하는 것이고 1이면 port_before_reset()으로 요청한 리셋이 일어났다. 칩을 리셋하는 항목은 위 예처럼
 * port_phase() == 0u일 때 port_before_reset()을 호출하고 실패하면 반환한 뒤 성공한 경우에만 리셋한다. 항목 스레드에서
 * 호출한다. */
uint32_t port_phase(void);
/* Notes in RAM that survives a reset that the next start goes on with phase 1 of this item. 0: it must not be started, and its
 * result stands: the information block is missing, so nobody could tell a reset from a first start (skipped), or an earlier
 * reset has lost the RAM (failed). Thread of the item.
 * 다음 기동에서 이 항목의 단계 1부터 이어 가도록 리셋 후에도 유지되는 RAM에 기록한다. 0이면 리셋을 시작하지 말고 판정된 결과를
 * 유지한다. 정보 블록이 없어 리셋과 첫 기동을 구분하지 못하면 건너뛰고, 앞선 리셋으로 RAM 내용이 사라졌으면 실패다. 항목
 * 스레드에서 호출한다. */
int port_before_reset(void);
/* The reset did not come: the next start is a first start again. Thread of the item.
 * 리셋이 일어나지 않아 다음 기동을 다시 첫 기동으로 본다. 항목 스레드에서 호출한다. */
void port_no_reset(void);

/* ---- for port_main.c and the items of port_boot.c -----------------------------------------------------
 * ---- port_main.c와 port_boot.c의 항목에서 사용 */
/* CPU faults that the running item has caused on purpose. Any other one fails the item.
 * 실행 중인 항목이 일부러 일으킨 CPU 결함이다. 다른 결함은 항목 실패로 처리한다. */
extern uint32_t port_faults_wanted;
/* Lines that the console has not taken as a whole, since the start.
 * 기동 이후 콘솔이 온전히 받지 못한 줄 수 */
extern uint32_t port_lines_lost;
/* Stack pointer of core 0 in main().
 * main()에서 코어 0의 스택 포인터 */
extern uintptr_t port_boot_sp;
/* Sends a line to the console. Returns 1 if all of it went out. The host test brings its own. Thread.
 * 콘솔로 한 줄을 보낸다. 전부 보내면 1을 반환한다. 호스트 테스트는 자체 구현을 쓴다. 스레드에서 호출한다. */
int port_write(const char *text, uint32_t len);
/* Ends the running item and its helpers. For port_run(), and for the host test, whose reset ends no thread. Thread.
 * 실행 중인 항목과 도우미를 끝낸다. port_run()과 리셋해도 스레드가 끝나지 않는 호스트 테스트용이다. 스레드에서 호출한다. */
void port_stop(void);
#if KW_CFG_SIM_BUS
/* What a reset does to the record of a chip that does not keep its RAM. For the host test.
 * RAM을 유지하지 않는 칩의 기록이 리셋으로 어떻게 바뀌는지 모사한다. 호스트 테스트용이다. */
void port_lose_ram(void);
#endif
/* Everything after the start of the kernel: prints the identity, runs the table, prints the end line and returns. Thread.
 * 커널 시작 후의 모든 작업이다. 식별 정보를 출력하고 테이블을 실행한 뒤 종료 줄을 출력하고 반환한다. 스레드에서 호출한다. */
void port_run(void);

#endif /* PORT_H / PORT_H 헤더 가드 */
