/* The conformance images of a port. An item is a function without arguments that calls PORT_CHECK() and returns; the table of an
 * image names them in the order in which they run:
 *
 *     static void item_time(void) { PORT_CHECK(kw_arch_time_us() != 0u); }
 *     const struct port_test port_tests[] = { PORT_TEST(1, "time.example", item_time) };
 *
 * port_main.c runs them one after the other in a thread of their own and prints one line "$KT,<level>,<result>,<code>,"<name>""
 * for each. Names and levels are those of the list "tests" of scripts/kwcli/data/port_contract.json. */
#ifndef PORT_H
#define PORT_H
#include "devicetree_generated.h"
#include <kw/kw.h>
#include <kw/kw_arch.h>
#include <kw/device.h>

struct port_test {
    const char *name;
    void (*fn)(void);
    uint8_t level;                      /* port level: 1 boots, 2 one core, 3 all cores, 4 drivers */
};
#define PORT_TEST(level, name, fn) { name, fn, level }

/* The table of the image, in rising order of the levels, and its length. */
extern const struct port_test port_tests[];
extern const unsigned port_num_tests;
#define PORT_MAX_TESTS 40u              /* rows for which the record that survives a reset has room */

/* Codes of a skipped item, field <code> of its line. */
#define PORT_SKIP_OPTION   1u           /* an option of the image is off */
#define PORT_SKIP_HARDWARE 2u           /* this chip or board has no such thing */
#define PORT_SKIP_OPERATOR 3u           /* somebody has to allow it or to help */
#define PORT_SKIP_FIXTURE  4u           /* port_fixture.h or port_fixture.dtsi of the board does not say what to use */

/* Records the line of the first check that fails, field <code> of the line of the item; the item goes on. Any context. */
#define PORT_CHECK(cond) do { if (!(cond)) port_fail(__LINE__); } while (0)
/* The same, and leaves the item: for a condition without which the rest makes no sense. Thread of the item. */
#define PORT_NEED(cond) do { if (!(cond)) { port_fail(__LINE__); return; } } while (0)
/* Leaves the item as skipped. Thread of the item, before the first check. */
#define PORT_SKIP(code) do { port_skip(code); return; } while (0)
void port_fail(uint32_t line);
void port_skip(uint32_t code);

/* What a wait may last longer than it should, in ticks. The host gives its simulated cores time when it likes. */
#if KW_CFG_SIM_BUS
#define PORT_LATE 5000u
#else
#define PORT_LATE 2u
#endif

/* ---- threads of an item ------------------------------------------------------------------------------ */
#define PORT_HELPERS    (KW_CFG_NUM_CORES > 1 ? KW_CFG_NUM_CORES : 2)
#define PORT_STACK      768u            /* bytes */
#define PORT_PRIO_HIGH  2u              /* more urgent than the item */
#define PORT_PRIO_ITEM  3u
#define PORT_PRIO_LOW   4u
/* Starts helper `n` of the item, 0 .. PORT_HELPERS - 1, which runs fn(arg). affinity: mask of cores or KW_AFFINITY_ANY. What
 * is left of it when the item returns is ended. Returns the thread. Thread of the item. */
kw_thread_t *port_spawn(uint32_t n, void (*fn)(void *), void *arg, uint8_t prio, uint32_t affinity);
/* Waits until every helper that was started has ended. 1: they have; 0: not within `ticks`. Thread of the item. */
int port_join(uint32_t ticks);

/* ---- items that reset the chip ----------------------------------------------------------------------- */
/* 0: the item runs for the first time; 1: the reset that it asked for with port_before_reset() has happened. An item that
 * resets the chip begins with
 *     if (port_phase() == 0u) { if (!port_before_reset()) return;  ... reset ...; }
 * Thread of the item. */
uint32_t port_phase(void);
/* Notes in RAM that survives a reset that the next start goes on with phase 1 of this item. 0: it must not be started, and its
 * result stands: the information block is missing, so nobody could tell a reset from a first start (skipped), or an earlier
 * reset has lost the RAM (failed). Thread of the item. */
int port_before_reset(void);
/* The reset did not come: the next start is a first start again. Thread of the item. */
void port_no_reset(void);

/* ---- for port_main.c and the items of port_boot.c ----------------------------------------------------- */
/* CPU faults that the running item has caused on purpose. Any other one fails the item. */
extern uint32_t port_faults_wanted;
/* Lines that the console has not taken as a whole, since the start. */
extern uint32_t port_lines_lost;
/* Stack pointer of core 0 in main(). */
extern uintptr_t port_boot_sp;
/* Sends a line to the console. Returns 1 if all of it went out. The host test brings its own. Thread. */
int port_write(const char *text, uint32_t len);
/* Ends the running item and its helpers. For port_run(), and for the host test, whose reset ends no thread. Thread. */
void port_stop(void);
#if KW_CFG_SIM_BUS
/* What a reset does to the record of a chip that does not keep its RAM. For the host test. */
void port_lose_ram(void);
#endif
/* Everything after the start of the kernel: prints the identity, runs the table, prints the end line and returns. Thread. */
void port_run(void);

#endif /* PORT_H */
