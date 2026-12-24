/* kw-rtos: the shared block, the first bytes of data RAM, as this firmware sees it.
 *
 * Whatever ran before the firmware (the ROM of the chip, perhaps a loader) and the firmware itself pass data through it:
 * which slot was started and why, a request for the next start, and the gates through which the firmware takes over the
 * cores that wait in the ROM. The layout, the constants and the protocol of the gates and of the relay word are fixed by
 * the boot contract, a document with a version; this header is the firmware's own copy of that data format and shares
 * no code with the other stages. Reference: boot-contract.md in the documents of the repository, section 5.
 *
 *   offset 0   relay word          address of the vector table of the running image, for a CPU without VTOR
 *   offset 4   struct kw_boot_info what was started and how; written before the firmware runs
 *   offset 36  struct kw_boot_req  request of the firmware for the next start
 *   offset 48  struct kw_boot_gate one for every core but core 0; core c uses gate[c - 1]
 *
 * arch/common/image.ld.in reserves KW_BOOT_SHARE_SIZE bytes at the base of data RAM. Nothing else may be placed there,
 * and start code neither initialises nor clears it: after power-on the block holds random bits until somebody has written
 * them. Usable from assembly: the numbers have no suffix. */
#ifndef KW_BOOT_SHARE_H
#define KW_BOOT_SHARE_H

/* Version of the block, of its constants and of the two protocols (kw_boot_info.version). A block with another number
 * must not be read any further. */
#define KW_BOOT_SHARE_VERSION 1
/* Address of the block. A host test points it at an array of its own. */
#ifndef KW_BOOT_SHARE_BASE
#define KW_BOOT_SHARE_BASE   KW_DT_DATA_RAM_BASE
#endif
/* Cores that the block has room for: gates + 1. */
#ifndef KW_BOOT_NUM_CPUS
#ifdef KW_DT_NUM_CPUS
#define KW_BOOT_NUM_CPUS     KW_DT_NUM_CPUS
#else
#define KW_BOOT_NUM_CPUS     1          /* a set without a devicetree */
#endif
#endif

#define KW_BOOT_GATE_OFFSET  48         /* of gate[0] */
#define KW_BOOT_GATE_SIZE    12         /* of one gate */
#define KW_BOOT_STOP         0x53544F50 /* gate.cmd: core 0 is here in THIS boot, answer */
#define KW_BOOT_SEEN         0x5345454E /* gate.ack: the core of the gate is alive and waits */
#define KW_BOOT_GO           0x474F4F4F /* gate.cmd: jump to gate.entry */

/* Bytes of the block: a multiple of 8, because the handler stacks follow it. */
#define KW_BOOT_SHARE_SIZE   ((KW_BOOT_GATE_OFFSET + KW_BOOT_GATE_SIZE * (KW_BOOT_NUM_CPUS - 1) + 7) / 8 * 8)

/* The last bytes of data RAM hold the stack and the variables of the earlier stages at every start. The running firmware may
 * use them, but not for what has to survive a reset (KW_RETAINED of kw/linker.h). */
#define KW_BOOT_LOADER_DATA_SIZE 4096

/* kw_boot_req */
#define KW_BOOT_REQ_MAGIC       0x3151524B              /* magic of a valid request */
#define KW_BOOT_REQ_TRY_BL1(s)  (s)                     /* start the loader in slot s = 1, 2 once */
#define KW_BOOT_REQ_TRY_FW(s)   (((s) - 2) << 2)        /* start the firmware in slot s = 3, 4 once */
#define KW_BOOT_REQ_RECOVERY    0x00000010              /* wait for an image by stream instead of reading storage */
#define KW_BOOT_REQ_WDT(sec)    (((sec) & 0xFF) << 8)   /* watchdog of a trial start, 0..255 seconds, 0: none */
#define KW_BOOT_REQ_LOADER_BITS 0x0000FFFF              /* the bits that earlier stages act on */
#define KW_BOOT_REQ_NO_MODULES  0x00010000              /* for the firmware itself: start without modules */
#define KW_BOOT_REQ_TRIAL_SENT  0x00020000              /* for the firmware itself: a trial was asked for */

/* kw_boot_info.flags */
#define KW_BOOT_F_REQ        0x01       /* a request was consumed */
#define KW_BOOT_F_RECOVERY   0x02       /* recovery was asked for and has not been served */
#define KW_BOOT_F_WDT        0x04       /* a watchdog runs since before the jump: serve it or stop it */
#define KW_BOOT_F_BL1_SIG    0x08       /* the loader carried a signature that was accepted */
#define KW_BOOT_F_FW_SIG     0x10       /* so did this firmware */
#define KW_BOOT_F_CLK        0x20       /* the clock tree is not that of the reset; clk_hz is valid */

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

/* kw_boot_info.medium: where the slots lie that bl1_slot and fw_slot name. */
enum { KW_BOOT_MEDIUM_EMMC_BOOT = 1, KW_BOOT_MEDIUM_EMMC_USER, KW_BOOT_MEDIUM_NOR, KW_BOOT_MEDIUM_STREAM };
/* kw_boot_info.bl1_how, fw_how: why that image was chosen. */
enum { KW_BOOT_HOW_NONE, KW_BOOT_HOW_CONFIRMED, KW_BOOT_HOW_TRIAL, KW_BOOT_HOW_LAST_RESORT, KW_BOOT_HOW_STREAM };
/* kw_boot_info.reset: reason of the last reset. 0x80 and above: specific to the chip. */
enum { KW_BOOT_RESET_UNKNOWN, KW_BOOT_RESET_POWER, KW_BOOT_RESET_PIN, KW_BOOT_RESET_WATCHDOG, KW_BOOT_RESET_SOFTWARE,
       KW_BOOT_RESET_LOCKUP, KW_BOOT_RESET_BROWNOUT };

/* What was started and how. Valid only if `version` is KW_BOOT_SHARE_VERSION and `crc` fits: a firmware that a debugger
 * has loaded finds random bits here. `version` never moves in a later version of the contract. */
struct kw_boot_info {
    uint32_t version;                   /* KW_BOOT_SHARE_VERSION */
    uint32_t rom;                       /* chip id << 16 | version of the ROM */
    uint8_t  medium;                    /* KW_BOOT_MEDIUM_* */
    uint8_t  reset;                     /* KW_BOOT_RESET_* */
    uint8_t  cores;                     /* cores that the ROM knows: those it parks + 1 */
    uint8_t  flags;                     /* KW_BOOT_F_* */
    uint8_t  bl1_slot, bl1_how;         /* 1, 2, or 0: no loader ran; KW_BOOT_HOW_* */
    uint8_t  fw_slot, fw_how;           /* 3, 4, or 0: by stream; KW_BOOT_HOW_* */
    uint8_t  reject[4];                 /* why slot 1..4 was not started */
    uint32_t bl1_version;               /* 0: no loader ran */
    uint32_t clk_hz;                    /* CPU clock at the jump, 0: unknown */
    uint32_t crc;                       /* CRC-32 (kw/crc.h) of the 28 bytes before */
};

/* What the firmware asks of the next start. Valid only with the magic and check == ~cmd. */
struct kw_boot_req {
    uint32_t magic;                     /* KW_BOOT_REQ_MAGIC */
    uint32_t cmd;                       /* KW_BOOT_REQ_* */
    uint32_t check;                     /* ~cmd */
};

/* Release of one parked core. The core reads cmd until it is KW_BOOT_STOP, then writes KW_BOOT_SEEN into ack until cmd
 * is KW_BOOT_GO, then jumps to `entry` with its number as the first argument, interrupts masked, without a stack.
 * Core 0 (kw_arch_start_secondaries()) writes ack = 0 and STOP, waits for SEEN, writes entry and GO. So a word that an
 * earlier boot has left in RAM starts no core. */
struct kw_boot_gate {
    volatile uint32_t cmd;              /* by core 0: KW_BOOT_STOP, KW_BOOT_GO */
    volatile uint32_t ack;              /* by the core of the gate: KW_BOOT_SEEN; cleared by core 0 */
    volatile uint32_t entry;            /* address to jump to while cmd is KW_BOOT_GO; bit 0 set on a Cortex-M */
};

struct kw_boot_share {
    volatile uint32_t vectors;          /* 0: the ROM handles exceptions itself, else address of the running image's
                                         * table, which is indexed by the exception number. One word for all cores */
    struct kw_boot_info info;
    struct kw_boot_req req;
#if KW_BOOT_NUM_CPUS > 1
    struct kw_boot_gate gate[KW_BOOT_NUM_CPUS - 1];
#endif
};
_Static_assert(sizeof(struct kw_boot_info) == 32 && sizeof(struct kw_boot_req) == 12 &&
               sizeof(struct kw_boot_gate) == KW_BOOT_GATE_SIZE && offsetof(struct kw_boot_share, info) == 4 &&
               offsetof(struct kw_boot_share, req) == 36 && sizeof(struct kw_boot_share) <= KW_BOOT_SHARE_SIZE,
               "the shared block is a data format: no member may move");
#if KW_BOOT_NUM_CPUS > 1
_Static_assert(offsetof(struct kw_boot_share, gate) == KW_BOOT_GATE_OFFSET, "the gates begin at KW_BOOT_GATE_OFFSET");
#endif

/* The block. Boot code of core 0; afterwards read only, but for the request. With a data cache, a request reaches the
 * next start only after kw_arch_dcache_clean(). */
#define KW_BOOT_SHARE ((struct kw_boot_share *)(uintptr_t)KW_BOOT_SHARE_BASE)
#endif /* !__ASSEMBLER__ */
#endif /* KW_BOOT_SHARE_H */
