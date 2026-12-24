/* For host tests: the first bytes of data RAM, and what the stage before a firmware does with them at a reset. It behaves as
 * the boot contract says and is no loader: it reads no image and starts none.
 *
 * This header stands in front of every other one in subsys/boot/kw_boot.c, too (CMakeLists.txt): it gives the component the
 * RAM of the stub instead of that of a board. */
#ifndef BOOT_STUB_H
#define BOOT_STUB_H

#include <stdint.h>

#define BOOT_STUB_WORDS     64          /* the block for 16 cores has 57 words; the rest shows a write behind it */
extern uint32_t boot_stub_ram[BOOT_STUB_WORDS];
#define KW_BOOT_SHARE_BASE  boot_stub_ram
#ifndef BOOT_STUB_CPUS                  /* the cores of the chip: those of the test variant, or more (CMakeLists.txt) */
#define BOOT_STUB_CPUS      KW_CFG_NUM_CORES
#endif
#define KW_BOOT_NUM_CPUS    BOOT_STUB_CPUS
#include <kw/boot_share.h>

/* RAM after the power has come back: random, the same for the same seed. */
void boot_stub_power_on(uint32_t seed);

/* A reset that keeps RAM. The stage takes what is meant for it out of the request (contract 5.3) and writes the relay word
 * and `info`, with a fitting CRC. NULL: it writes no information block, as when a debugger starts the firmware.
 * Returns the request that it acts on, 0 without a valid one. */
uint32_t boot_stub_reset(const struct kw_boot_info *info);

/* Writes the CRC that fits to the other fields. */
void boot_stub_seal(struct kw_boot_info *info);

#endif /* BOOT_STUB_H */
