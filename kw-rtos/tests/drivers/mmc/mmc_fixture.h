/* What the suites of the eMMC subsystem share. The suites know no controller: they use the device model, the calls of
 * kw/emmc.h and the class part of the host. <host>_fixture.c brings the hardware; the overlay of an area gives the host the
 * alias mmc0, the partitions "fs", "data", "facts" (read-only), "fw-a" (boot 1) and "fw-b" (boot 2), a second host "emmc1"
 * with nothing behind it, and the block device blk0. HOST has 8 data lines, 52 MHz, high speed and the pin RST_n.
 *
 * DEFINES MMC_WITH_FS=1 adds the suite of the file system, 2 runs it alone. MMC_BOARD_ONLY=1 runs only the short one that fits a
 * board whose HOST has less, MMC_SWEEP=1 only the one that lets the controller fail, 2 only the one in which its internal DMA does
 * not confirm a stop, MMC_RANGES=1 only those of the requests that leave the device and of the guards, MMC_BOOT_WP=1 only that of
 * the protected boot areas, MMC_DOOR=1 only that of the door through which every command leaves (drivers/mmc/mmc_owner.h).
 * An area runs on the real kernel, or, with DEFINES MMC_STAND_IN=1, on the one-thread stand-in, where time is virtual: only
 * there a limit of 60 seconds can be waited for. */
#ifndef MMC_FIXTURE_H
#define MMC_FIXTURE_H

#include <devicetree_generated.h>
#include <kw/emmc.h>
#include "mmc/mmc_owner.h"
#include "mmc_life.h"
#include "emmc_card_model.h"
#include "kw_sim_bus.h"
#include "kw_test.h"

#ifndef MMC_STAND_IN
#define MMC_STAND_IN 0
#endif
#ifndef MMC_BOARD_ONLY
#define MMC_BOARD_ONLY 0
#endif
#ifndef MMC_SWEEP
#define MMC_SWEEP 0
#endif
#ifndef MMC_RANGES
#define MMC_RANGES 0
#endif
#ifndef MMC_BOOT_WP
#define MMC_BOOT_WP 0
#endif
#ifndef MMC_DOOR
#define MMC_DOOR 0
#endif
#ifndef MMC_WITH_FS
#define MMC_WITH_FS 0
#endif

#define HOST        KW_DT_ALIAS_MMC0
#define NO_CARD     KW_DT_ALIAS_MMC1
#define H           ((struct kw_mmc_host *)HOST->data)
#define USER        KW_EMMC_AREA_USER
#define BOOT1       KW_EMMC_AREA_BOOT1
#define BOOT2       KW_EMMC_AREA_BOOT2
#define A_BLOCKS    30535680u           /* of the parts 'A' and 'C' */
#define A_BOOT      1024u
#define B_BLOCKS    2097152u            /* of the part 'B' */
#define TICK_MS     (1000u / KW_CFG_TICK_HZ)

/* ---- <host>_fixture.c -------------------------------------------------------------------------------------------------- */
/* Places the register models on the bus. Once, behind kw_sim_bus_reset(). */
void mmc_hw_map(void);
/* Power-on state of the controller models, with mmc_card behind HOST; the data of its driver zero, as after a reset. */
void mmc_hw_power_on(void);
/* 1: a clock of the controller is on. */
int mmc_hw_running(void);
/* 1: the driver of HOST has no request. */
int mmc_hw_idle(void);
/* DMA mappings that the driver of HOST keeps while no request runs. */
uint32_t mmc_hw_mapped(void);
/* The card clock that HOST sets when it is asked for at most `most` Hz. */
uint32_t mmc_hw_hz(uint32_t most);
/* 0: the controller has no setting for the timing of the bus, and its model follows the device. */
int mmc_hw_timing(void);
/* 1: from now on the controller of HOST finishes no command; 0: it works again. */
void mmc_hw_dead(int on);
/* 1: whatever reaches the controller of HOST from now on, a command, a clock or RST_n, is a violation; 0: it may work again. */
void mmc_hw_quiet(int on);
/* Blocks that the DMA of the controller has moved since mmc_hw_power_on(). */
uint32_t mmc_hw_dma_blocks(void);
/* Ends a transfer that the DMA of the controller has under way, without its driver. */
void mmc_hw_stop_dma(void);
/* 1: the controller has a data phase under way. Not from a callback of the bus. */
int mmc_hw_in_data(void);
/* 1: the bus clock of the controller can be switched off; 0: it always runs. */
int mmc_hw_gated(void);
/* The clocks of the chip as after a reset, for a test that starts the whole system anew; behind kw_sim_bus_reset(). */
void mmc_hw_new_clocks(void);
/* fn is called before every command of HOST, until mmc_hw_power_on(): other threads get their turn. A host that blocks in its
 * requests need not do anything. */
void mmc_hw_between(void (*fn)(void));
/* fn is called when HOST begins a request, before it asks for its pass (drivers/mmc/mmc_owner.h), until mmc_hw_power_on(). 1; 0: the
 * driver of HOST has no place for that, and nothing happens. */
int  mmc_hw_entry(void (*fn)(void));

/* ---- the device -------------------------------------------------------------------------------------------------------- */
uint32_t mmc_host_irq(void);            /* the interrupt line of HOST, 0 if it has none */
extern struct emmc_card mmc_card;
uint64_t mmc_now_ms(void);              /* time of the bus and of the device */

/* A new device ('A' to 'C' of emmc_card_fixture()) and power-on state of the chip; nothing is probed. The violations so far
 * must be 0, and the driver of HOST has to give everything back when it is removed. */
void mmc_power_on(char part);
/* A new device of another size, not probed: it has `blocks` blocks, states `sec_count` in EXT_CSD and `csd_blocks` in the CSD, in
 * whole MiB (0: as a large device does, C_SIZE 0xFFF), and has boot areas of `boot` x 128 KiB. */
void mmc_power_on_sized(char part, uint32_t blocks, uint32_t sec_count, uint32_t csd_blocks, uint32_t boot);
/* The same, and the host is probed. Returns the state of HOST, KW_DEV_*. The log starts behind the probe. */
uint32_t mmc_start(char part);
/* The power of the device alone goes and comes back. mmc_power_cycle_at: at its n-th command from now, 0 being the next.
 * mmc_power_cycles_left: 1 while that has not happened. */
void mmc_power_cycle(void);
void mmc_power_cycle_at(uint32_t n);
int mmc_power_cycles_left(void);
/* Probes; returns the number of devices that failed. */
int mmc_probe(void);
/* Suspend and resume of all devices: a new attach, with the board that h->caps and h->f_max describe. Returns the state of
 * HOST. The log starts behind the suspend. */
uint32_t mmc_reattach(void);
/* The device is in transfer state, not busy, in the user area, on the width and timing that the card state names, and the clock is
 * the one of the last mmc_probe() or mmc_reattach(); nobody has the lock; no rule was broken. */
int mmc_sound(void);
/* No rule was broken: by the drivers on the bus, by the host towards the device; and but for the suites that go for it the door and
 * the host driver had nothing to refuse. Prints the last one otherwise. */
int mmc_clean(void);
/* The record of the storage guard as after a reset (kw/guard.h): writes are allowed again. mmc_power_on() does the same. */
void mmc_guard_forget(void);
/* Forgets the violations: after a loss of power that the host cannot know of, its next commands break rules. */
void mmc_forgive(void);

/* ---- the log of the device ---------------------------------------------------------------------------------------------- */
/* The events since the last emmc_card_log_clear(), separated by a space: "<command>:<argument in hex>"; "R" for RST_n, left
 * out if the text has none; "B<Hz>/<width>/<high speed>", or "B0" for a stopped clock, for a change of the bus. The steps that
 * a host makes between two commands count as one change, and none if they end where they began; <high speed> does not count for a
 * host without that setting. Is it this text, with the rates that HOST makes of those that the text
 * asks for? Prints both when they differ, and starts a new log. */
int mmc_logged(const char *want);
/* Number of events of a command with this argument, or of EMMC_EV_RST_N with 0. */
uint32_t mmc_count(uint8_t command, uint32_t arg);

/* ---- data --------------------------------------------------------------------------------------------------------------- */
#define BUF_BLOCKS  1000u
extern uint8_t mmc_buf[BUF_BLOCKS * 512u + 8u], mmc_back[BUF_BLOCKS * 512u + 8u];      /* aligned to 64 bytes */
/* Contents that depend on seed and place. same: is it in buf? */
void mmc_fill(uint8_t *buf, uint32_t blocks, uint32_t seed);
int  mmc_same(const uint8_t *buf, uint32_t blocks, uint32_t seed);
/* The same for the medium of the device, without a command. */
void mmc_put(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed);
int  mmc_holds(uint32_t area, uint32_t block, uint32_t blocks, uint32_t seed);

/* ---- faults that happen again and again ---------------------------------------------------------------------------------- */
enum { FAULT_CRC, FAULT_SILENT };       /* of the response; no answer */
/* Every command `index` gets this fault, `skip` of them later on (0: from the next one), `times` in a row. times 0: off. */
void mmc_fault_on(uint8_t index, int fault, uint32_t skip, uint32_t times);

/* ---- suites -------------------------------------------------------------------------------------------------------------- */
/* A suite is one file with a table of static test functions, so that one that is missing there is an unused function. */
void mmc_run(const struct kw_test *tests, unsigned n);
#define MMC_SUITE_BEGIN(name)   static const struct kw_test name##_tests[] = {
#define MMC_SUITE_END(name)     }; void name(void) { mmc_run(name##_tests, sizeof name##_tests / sizeof name##_tests[0]); }
void emmc_core(void);
void emmc_errors(void);
void emmc_pm(void);
void emmc_board(void);
void emmc_fs(void);
void mmc_sweep(void);
void mmc_stuck(void);
void emmc_ranges(void);
void emmc_guard(void);
void emmc_boot_wp(void);
void mmc_door(void);

#endif /* MMC_FIXTURE_H */
