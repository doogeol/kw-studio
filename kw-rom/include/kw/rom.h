/* kw-rom: the one header of the ROM code (BL0): the hooks of SoC and board with their defaults, and every function that
 * crosses a file. Every C file includes it first. */
#ifndef KW_ROM_H
#define KW_ROM_H
#include <stddef.h>
#include <stdint.h>
#include <devicetree_generated.h>       /* numbers of SoC and board, KW_DT_*: scripts/kwdtgen.py */
#include <kw_levels.h>                  /* comments: a new file of SoC or board builds this again: cmake/kw_dts.cmake */
#include <kw_soc.h>                     /* hook functions; the include path decides which files these are: cmake/kw_chain.cmake */
#include <kw_board.h>
#include <kw/reg.h>
#include <kw/boot_share.h>
#include <kw/arch.h>
#include <kw/drivers/watchdog.h>        /* every loop that can wait longer than 1 ms calls kw_wdt_feed() */

#ifdef KW_HOST_TEST
void     host_fail_signal(void);        /* counts the rounds of rom_main(); leaves it by longjmp at the test's limit */
#undef  board_fail_signal
#define board_fail_signal() host_fail_signal()
#endif

/* Hooks of SoC and board. kw_soc.h or kw_board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults, so a build can never contain a hook that is silently not called. What a hook must do:
 *   void soc_early_init(void)      first C call on core 0: clock gates and pins of the ROM's own devices; the reset
 *                                  clock stays
 *   uint32_t soc_reset_reason(void)  code of contract 5.2, 0 = unknown
 *   void soc_emmc_clock_on(void)   clock and block reset of the eMMC host; DW MSHC: also the drive-clock phase, which
 *                                  must not be zero because the driver uses the hold register
 *   void soc_emmc_glue(void)       DWC_mshc: vendor area (card type, pads) and card detect: where the SoC does not tie
 *                                  that input, Host Control 1 (0x28) = 0xC0 forces "card present"
 *   int soc_stream_allowed(void)   0 = the recovery stream was removed for ever (OTP)
 *   uint32_t rom_floor(uint32_t type)  lowest rollback level accepted for an image type (contract 4.6)
 *   int rom_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
 *                                  0 = accept. h = the header as it was checked; sizes are h->payload_size and
 *                                  h->sig_size; sig_size 0 = no block, the hook decides
 *   int board_strap_recovery(void) 1 = a strap asks for the stream instead of storage; read in every round
 *   void board_fail_signal(void)   nothing could be started, or an exception in the ROM: LED, pin
 *   uint32_t board_media(void)     order of the storage media, first in bits 7:0, 0 ends; for a board with a strap, the others
 *                                  say it in the devicetree
 *   uint32_t board_id(void)        board id for the identity check, 0 = unknown: any board passes */
#ifndef soc_early_init
#define soc_early_init()       ((void)0)
#endif
#ifndef soc_reset_reason
#define soc_reset_reason()     0u
#endif
#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()    ((void)0)
#endif
#ifndef soc_emmc_glue
#define soc_emmc_glue()        ((void)0)
#endif
#ifndef soc_stream_allowed
#define soc_stream_allowed()   1
#endif
#ifndef board_media
#define board_media()          KW_DT_BOOT_MEDIA
#endif
#ifndef board_id
#define board_id()             KW_DT_BOARD_ID
#endif
#ifndef board_strap_recovery
#define board_strap_recovery() 0
#endif
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
#ifdef rom_floor
#define KW_ROM_HAS_FLOOR 1
#else
#define KW_ROM_HAS_FLOOR 0
#endif
#ifdef rom_sig_check
#define KW_ROM_HAS_SIG 1
#else
#define KW_ROM_HAS_SIG 0
#define rom_sig_check(h, payload, sig) 0
#endif

/* Everything below runs on core 0 only, in Thread mode with interrupts masked, on the ROM's own stack.
 * No image may call it: the ROM offers no services. Results: 0 = done, -1 = failed, unless stated. */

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

/* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; len may be 0. Serves the watchdog every 4 KiB. */
uint32_t kw_crc32(const void *p, uint32_t len);
/* Waits at least ms milliseconds at the reset clock and at most twice as long (KW_DT_LOOP_CYCLES);
 * serves the watchdog once per millisecond. */
void kw_delay_ms(uint32_t ms);
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* the compiler may call it too */
#endif
/* Examines nslots (1 or 2) slots from slot0 for an image of `type` (KW_IMG_TYPE_*; 0 = either, stream only),
 * orders them as contract 4.1 says (`want` = slot named by the request, 0 = none), loads and starts the
 * first of rank >= minrank that passes (2 = requested and confirmed images only, 1 = all). Writes the reject
 * codes of slots 1..4 into the information block. Returns only when nothing was started: the reject code of
 * the candidate handled last. */
uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank);
/* Leaves the ROM for ever: barriers, MSP = word 0 and pc = word 1 of the table at `table`, r0 = shared
 * block, r1 = 0x4342574B. Host tests: the harness records the jump and leaves by longjmp. */
void rom_jump(uint32_t table) __attribute__((noreturn));
void rom_main(void) __attribute__((noreturn));      /* called by the reset code on core 0, bss cleared */
void rom_fault(void) __attribute__((noreturn));     /* every exception inside the ROM: signal, reset request */
extern uint32_t rom_req;                /* bits 15:0 of the request of this start (contract 5.3), 0 = none */
extern uint8_t rom_blk[512] __attribute__((aligned(4)));     /* the one block buffer: a header block, then a state block */

/* Medium layer (rom_medium.c). */
int  medium_open(uint32_t medium);      /* KW_MEDIUM_*: start it from reset; -1 absent, dead or not built in */
/* Reads n blocks of 512 bytes from block blk of a slot (1..4; 0 = the stream) to dst (word aligned).
 * blk counts from the first block of the slot. The stream reads forward only. -1 without any access when a block lies outside
 * of the slot. */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/* 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than they are; or it
 * could not be asked. 0: not so, and every medium that is no NOR. Overwrites rom_blk. */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
void medium_close(void);                /* before the jump: eMMC CMD0; stream: sends 'K' and lets it leave the line */

/* Recovery stream (stream.c) on the UART that the board names as KW_DEV_RECOVERY_UART. */
void stream_open(void);                 /* UART on */
/* Block blk of the stream, asked for with '?'; blocks before it are received and dropped. */
int  stream_read(uint32_t blk, uint8_t *dst);
#endif
