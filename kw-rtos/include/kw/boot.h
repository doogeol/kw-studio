/* kw-rtos: what the firmware knows about its own start, and what it asks of the next one. Component boot, KW_CFG_BOOT=1.
 *
 * The stage that ran before the firmware (the ROM of the chip, perhaps a loader) leaves an information block in the
 * first bytes of data RAM (kw/boot_share.h). The reset code of core 0 calls kw_boot_init(), which checks the block and
 * copies it to private RAM; every other function here answers from that copy.
 *
 * A start without a valid block is normal: a debugger has loaded the image, or the chip has no such ROM. It means "no
 * loader": kw_boot_info() returns NULL and core 0 works alone, because nobody has said where the other cores wait.
 * KW_CFG_BOOT_REQUIRE_INFO=1 makes it fatal.
 *
 * KW_CFG_BOOT=0 is for a chip that has no such ROM: every core starts in the image itself and waits in kw_arch_park. What
 * then remains of this header are inline functions that say "no block, all cores", so that a caller needs no #if.
 * kw_boot_trial_end(), kw_boot_request() and kw_boot_reset() are missing there: who calls them needs the block. */
#ifndef KW_BOOT_H
#define KW_BOOT_H

#include <stddef.h>
#include <stdint.h>
#include <kw/boot_share.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

#if KW_CFG_BOOT
/* Reads the shared block, once per start: checks version and CRC of the information block and copies it, takes the
 * request bits that belong to the firmware and clears the request, so that each of its bits acts in one start only.
 * KW_BOOT_REQ_TRIAL_SENT alone stays in RAM while this start is itself a trial: if the image never gets as far as to
 * confirm, the image that runs next finds the bit.
 * KW_OK; KW_ENOENT: no valid block. Ends in kw_fatal_hook(6) if a valid block names more cores than KW_BOOT_NUM_CPUS (the
 * gates of the others would lie in RAM that this image uses for something else) or, on a board without a clock hook
 * (KW_CFG_BOARD_CLOCK_INIT=0), a CPU clock other than KW_CFG_CPU_HZ.
 * Boot, core 0: the reset code calls it when .bss is cleared, before kw_soc_early_init(). Nobody else does. */
int kw_boot_init(void);

/* What was started and how: the private copy of the information block, or NULL without a valid one. Any context. */
const struct kw_boot_info *kw_boot_info(void);

/* Cores that kw_arch_start_secondaries() may release, core 0 included: the smaller one of what the block says and
 * KW_CFG_NUM_CORES; 1 without a valid block. A further core of the chip stays where it waits: this image has neither a stack
 * nor a place in the kernel for it. Any context. */
uint32_t kw_boot_cores(void);

/* 1: an earlier stage has set the clock tree (KW_BOOT_F_CLK), and the CPU runs at KW_CFG_CPU_HZ. 0: anything else, also
 * without a valid block. It says nothing about the other clocks of the chip: a board that has a clock hook runs it at every
 * start, whatever the answer (kw/board_clock.h). Any context. */
int kw_boot_clock_ready(void);

/* The bits 31:16 of the request that this start has found: KW_BOOT_REQ_NO_MODULES, KW_BOOT_REQ_TRIAL_SENT. 0 if there was
 * no valid request. Any context. */
uint32_t kw_boot_request_bits(void);

/* 1: this start is a trial, of the firmware or of the loader before it (fw_how or bl1_how is KW_BOOT_HOW_TRIAL), and nobody
 * has confirmed it yet. If the block has KW_BOOT_F_WDT, the watchdog belongs to the trial until then: do not reprogram it.
 * 0: anything else, also without a valid block. Any context. */
int kw_boot_trial_pending(void);

/* Ends that state: kw_boot_trial_pending() is 0 from here on. For the one that has confirmed every stage which ran on trial
 * in the boot medium, and nobody else. Thread or boot. */
void kw_boot_trial_end(void);

/* Writes the request for the next start. An earlier request that is still valid is kept, except for the bits `clear`; then
 * the bits `set` are added. Either is made of the KW_BOOT_REQ_ constants; `clear` = 0xFFFFFFFF starts from nothing. It
 * acts at the next reset, whoever causes it, and is lost with the power. With a data cache it is cleaned to RAM.
 * KW_OK. Thread or boot; one caller at a time, because it reads, changes and writes. */
int kw_boot_request(uint32_t set, uint32_t clear);

/* Brings what was written to every storage device onto its medium (kw_storage_sync_all(), kw/storage.h), then resets the
 * chip. An error of a device does not stop the reset: nobody is left who could act on it. Thread context: a handler that
 * cannot wait for storage calls kw_arch_reset(). Does not return. */
void kw_boot_reset(void) __attribute__((noreturn));

#else   /* no stage of the boot contract: the same questions with the answers of a start without a block, for all cores */
static inline int kw_boot_init(void) { return KW_ENOENT; }
static inline const struct kw_boot_info *kw_boot_info(void) { return NULL; }
static inline uint32_t kw_boot_cores(void) { return KW_CFG_NUM_CORES; }
static inline int kw_boot_clock_ready(void) { return 0; }
static inline uint32_t kw_boot_request_bits(void) { return 0u; }
static inline int kw_boot_trial_pending(void) { return 0; }
#endif /* KW_CFG_BOOT */

#ifdef __cplusplus
}
#endif
#endif /* KW_BOOT_H */
