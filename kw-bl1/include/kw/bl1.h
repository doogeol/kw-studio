/* kw-bl1: the header that every source file of BL1 includes first: the facts and options of the build, the defaults of the
 * chip and board hooks, and every function that one source file of BL1 offers to another.
 *
 * BL1 is the second boot stage. The ROM loads it into the end of code RAM; it picks a firmware image from
 * storage, loads it below itself and jumps to it. "Contract" in the comments is the written boot contract 1.0
 * between ROM code, BL1 and firmware; "contract 2.3" is its section 2.3 (doc/boot-contract.md). */
#ifndef KW_BL1_H
#define KW_BL1_H
#include <devicetree_generated.h>       /* KW_DT_*: the hardware of the board, from its devicetree */
#include <kw/kw_config.h>               /* KW_CFG_*: the software options */
#include <kw_soc.h>                     /* hook functions of the chip and of the board; the include path decides which */
#include <kw_board.h>
#include <kw/reg.h>                     /* rd32() ... wr8(), ram_ptr(), TMO() */
#include <kw/boot_share.h>              /* numbers and structures of the contract */
#include <kw/layout.h>                  /* KW_BL1_BASE */
#include <kw/arch.h>                    /* kw_arch_reset() */
#include <kw/drivers/clock.h>           /* kw_clock_init() */
#include <kw/drivers/watchdog.h>        /* kw_wdt_feed(), for every loop that can wait; kw_wdt_arm() */

#define SHARE bl1_share

/* Hooks of chip and board. kw_soc.h or kw_board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults. A hook that is not named here does not exist. */
/* soc_fixups(rom): first call of bl1_main(): every work-around whose range of ROM versions holds rom (0 = unknown). */
#ifndef soc_fixups
#define soc_fixups(rom)       ((void)(rom))
#endif
/* soc_emmc_clock_on(): clock and block reset of the eMMC host; on DW MSHC also the phase of the drive clock. */
#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()   ((void)0)
#endif
/* soc_emmc_glue(): DWC_mshc only, after its reset: vendor area; card detect, where the SoC does not tie it. */
#ifndef soc_emmc_glue
#define soc_emmc_glue()       ((void)0)
#endif
/* board_id(): board id for the identity check of a firmware; 0 = every board. A board that reads it from a strap names it. */
#ifndef board_id
#define board_id()             KW_DT_BOARD_ID
#endif
/* board_medium(): the storage medium (1, 2 or 3, one that this build has) that is searched first when the information block
 * names none. A build with eMMC and NOR searches the other one after it. */
#ifndef board_medium
#define board_medium()         (KW_DT_BOOT_MEDIA & 0xFFu)
#endif
/* board_fail_signal(): nothing could be started, or an exception: a LED, a pin. */
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
/* bl1_floor(): the lowest anti-rollback level of a firmware; naming it builds the check. */
#ifdef bl1_floor
#define KW_BL1_HAS_FLOOR 1
#else
#define KW_BL1_HAS_FLOOR 0
#endif
/* bl1_sig_check(h, payload, sig): 0 = accept. h = the header as it was checked; the sizes are h->payload_size and
 * h->sig_size. It runs for every image: with h->sig_size == 0 there is no signature block at sig. */
#ifdef bl1_sig_check
#define KW_BL1_HAS_SIG 1
#else
#define KW_BL1_HAS_SIG 0
#define bl1_sig_check(h, payload, sig) 0
#endif
#if KW_CFG_BL1_SIG_REQUIRED && !KW_BL1_HAS_SIG
#error "KW_CFG_BL1_SIG_REQUIRED needs a bl1_sig_check() named in kw_soc.h or kw_board.h"
#endif

/* Everything below runs on the core that the ROM started, in Thread mode with interrupts masked, on BL1's
 * own stack. Results: 0 = done, -1 = failed, unless stated. */

/* 1 = the n units from start on lie inside [0, limit). Nothing is added, so nothing can wrap. */
static inline int span_ok(uint32_t start, uint32_t n, uint32_t limit)
{
    return start <= limit && n <= limit - start;
}
/* A function of one file that the host tests call directly too: a check behind another check is reached in no other way. */
#ifdef KW_HOST_TEST
#define KW_HOST_STATIC
#else
#define KW_HOST_STATIC static
#endif

/* Library (lib/). */
uint32_t kw_crc32(const void *p, uint32_t len);     /* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; serves the watchdog every 4 KiB */
void kw_delay_ms(uint32_t ms);                      /* at least ms milliseconds at the clock BL1 has set; serves the watchdog once per ms */
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* the compiler may call it too */
#endif

/* Examines nslots (1 or 2) slots from slot0 for a firmware image, gives each its class (contract 4.1, with
 * the trial and tried words), records the start of a trial, loads and starts the first image that passes.
 * Writes the reject codes of slots 3 and 4. Returns only when nothing was started: the last reject code. */
uint32_t bl1_boot_pair(uint32_t slot0, uint32_t nslots);
/* Leaves BL1: vector base back to the ROM, barriers, MSP = word 0 and pc = word 1 of the table at `table`,
 * r0 = shared block, r1 = 0x4342574B. */
void bl1_jump(uint32_t table) __attribute__((noreturn));
/* From the entry code: share = r0 and magic = r1 as the ROM passed them. */
void bl1_main(uint32_t share, uint32_t magic) __attribute__((noreturn));
/* Every exception inside BL1, and every planned return to the ROM: failure signal, reset request. */
void bl1_fault(void) __attribute__((noreturn));
extern struct kw_share *bl1_share;      /* the shared block, or a private stand-in when the block is of a later contract */
extern uint32_t bl1_rom;                /* version of the ROM that started this BL1 (information block), 0 = unknown */
extern uint32_t bl1_chip;               /* chip id this image runs on: from the information block, else of the build */
extern uint32_t bl1_wdt;                /* watchdog seconds for a trial start: request, else KW_CFG_BL1_TRIAL_WDT_S; 0 = none */
extern uint8_t bl1_blk[512] __attribute__((aligned(4)));     /* the one block buffer: a header block, then a state block */

/* Medium layer (subsys/boot/bl1_medium.c). */
uint32_t medium_cur(void);              /* the medium opened last (KW_MEDIUM_*); 0 when the two copies of it differ */
int  medium_open(uint32_t medium);      /* KW_MEDIUM_*: start it from reset, whatever the ROM left; -1 absent or not built in */
/* n blocks from block blk of slot 3 / 4 (0 = stream); -1 without any access for another slot or a block outside of it. */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/* Stores the 4 bytes at offset off of bl1_blk in the state block, block 1 of the slot: NOR programs them (bits only clear), eMMC
 * reads the block again, changes them and writes it. The caller reads back. -1 without any access when off is not the place of
 * a tried word or the slot is not 3 or 4: BL1 writes nothing else (contract 4.2). */
int  medium_mark(uint32_t slot, uint32_t off);
/* 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than they are; or it
 * could not be asked. 0: not so, and every medium that is no NOR. Overwrites bl1_blk. */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
void medium_close(void);                /* before the jump: eMMC CMD0; stream: sends 'K' */

/* Own recovery stream (subsys/stream/stream.c, only with KW_DT_BOOT_STREAM) on the UART that the board calls
 * kw,recovery-uart. */
void stream_open(void);                 /* UART on */
int  stream_read(uint32_t blk, uint8_t *dst);   /* block blk, asked for with '?' */
#endif
