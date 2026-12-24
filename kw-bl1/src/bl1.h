/* kw-bl1: the one internal header: the numbers and structures of the boot contract, register access, the
 * defaults of the chip and board hooks, and every function that one source file of BL1 offers to another.
 *
 * BL1 is the second boot stage. The ROM loads it into the end of code RAM; it picks a firmware image from
 * storage, loads it below itself and jumps to it. "Contract" in the comments is the written boot contract 1.0
 * between ROM code, BL1 and firmware; "contract 2.3" is its section 2.3. */
#ifndef BL1_H
#define BL1_H
#include <stddef.h>
#include <stdint.h>
#include <chip.h>                       /* numbers of the chip; the include path decides which one */
#include <board.h>
#include <hooks.h>                      /* hook functions of the chip, C only */
#include "layout.h"                     /* KW_BL1_BASE */

/* Boot contract 1.0: this project's own copy of the numbers. */
#define KW_IMG_MAGIC     0x474D494Bu
#define KW_IMG_TYPE_BL1  1u
#define KW_IMG_TYPE_FW   2u
#define KW_SLOT_BL1      0x10000u
#define KW_SLOT_FW       0x70000u
#define KW_K_CONFIRM     0x4B4F4B4Fu
#define KW_K_TRIAL       0x4C495254u
#define KW_K_TRIED       0x44495254u
#define KW_JUMP_MAGIC    0x4342574Bu
#define KW_REQ_MAGIC     0x3151524Bu
#define KW_REQ_RECOVERY  0x10u
#define KW_REQ_ROUNDS    10u            /* rounds on the stream alone after a recovery request (contract 5.3) */
#define KW_INFO_F_RECOVERY 0x02u
#define KW_INFO_F_WDT    0x04u
#define KW_INFO_F_FW_SIG 0x10u
#define KW_INFO_F_CLK    0x20u
enum { KW_RJ_NONE, KW_RJ_BOOTED, KW_RJ_USABLE, KW_RJ_READ_HDR = 0x10, KW_RJ_MAGIC, KW_RJ_HDR_VERSION, KW_RJ_HDR_CRC,
       KW_RJ_TYPE, KW_RJ_FLAGS, KW_RJ_CPU, KW_RJ_IDENT, KW_RJ_RANGE, KW_RJ_MIN_ROM, KW_RJ_MIN_BL1, KW_RJ_ROLLBACK,
       KW_RJ_READ_PAYLOAD = 0x20, KW_RJ_PAYLOAD_CRC, KW_RJ_SIGNATURE };
enum { KW_MEDIUM_EMMC_BOOT = 1, KW_MEDIUM_EMMC_USER, KW_MEDIUM_NOR, KW_MEDIUM_STREAM };

struct kw_img_id { uint16_t chip, board; };
struct kw_img_hdr {
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t payload_size, load_addr, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp, payload_crc;
    struct kw_img_id ids[8];
    uint32_t reserved[11];
    uint32_t hdr_crc;
};
_Static_assert(sizeof(struct kw_img_hdr) == 128 && offsetof(struct kw_img_hdr, hdr_crc) == 124, "image header");

struct kw_share {
    volatile uint32_t vectors;
    uint32_t version, rom;
    uint8_t  medium, reset, cores, flags;
    uint8_t  bl1_slot, bl1_how, fw_slot, fw_how;
    uint8_t  reject[4];
    uint32_t bl1_version, clk_hz, crc;
    uint32_t req_magic, req_cmd, req_check;
};
_Static_assert(sizeof(struct kw_share) == 48 && offsetof(struct kw_share, crc) == 32, "share block");

#ifdef KW_HOST_TEST                     /* tests/host/bus.c: registers go to the models, RAM to host arrays */
uint32_t host_rd(uint32_t addr, uint32_t size);
void     host_wr(uint32_t addr, uint32_t size, uint32_t val);
void    *host_ram(uint32_t addr);
void     host_fail_signal(void);        /* counts the rounds of bl1_main(); leaves it by longjmp at the test's limit */
void     host_reset(void) __attribute__((noreturn));    /* records the reset request, leaves by longjmp */
#define rd32(a)    host_rd((a), 4)
#define rd16(a)    host_rd((a), 2)
#define rd8(a)     host_rd((a), 1)
#define wr32(a, v) host_wr((a), 4, (v))
#define wr16(a, v) host_wr((a), 2, (v))
#define wr8(a, v)  host_wr((a), 1, (v))
#define ram_ptr(a) host_ram(a)
#undef  board_fail_signal
#define board_fail_signal() host_fail_signal()
#undef  chip_reset
#define chip_reset()        host_reset()
#else
#define rd32(a)    (*(volatile uint32_t *)(a))
#define rd16(a)    (*(volatile uint16_t *)(a))
#define rd8(a)     (*(volatile uint8_t *)(a))
#define wr32(a, v) ((void)(*(volatile uint32_t *)(a) = (v)))
#define wr16(a, v) ((void)(*(volatile uint16_t *)(a) = (uint16_t)(v)))
#define wr8(a, v)  ((void)(*(volatile uint8_t *)(a) = (uint8_t)(v)))
#define ram_ptr(a) ((void *)(a))
#endif
#define SHARE bl1_share

/* Bounds are counted polls: one millisecond = the polls the fastest poll loop can make at the highest clock
 * BL1 runs with, so a bound never ends before its nominal time. */
#define KW_POLLS_PER_MS ((KW_CHIP_CLOCK_HZ / 1000u + KW_CHIP_POLL_CYCLES - 1u) / KW_CHIP_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_CHIP_CLOCK_HZ / 1000u + KW_CHIP_LOOP_CYCLES - 1u) / KW_CHIP_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)

/* Hooks of chip and board. hooks.h or board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults. A hook that is not named here does not exist. */
/* chip_fixups(rom): first call of bl1_main(): every work-around whose range of ROM versions holds rom (0 = unknown). */
#ifndef chip_fixups
#define chip_fixups(rom)       ((void)(rom))
#endif
/* chip_clock_init(): PLL and dividers; returns the CPU clock in Hz, 0 = unchanged. Its wait for lock is bounded;
 * without lock the reset clock stays and 0 is returned. */
#ifndef chip_clock_init
#define chip_clock_init()      0u
#endif
/* chip_wdt_kick(): serves a running watchdog; called from every loop that can wait. */
#ifndef chip_wdt_kick
#define chip_wdt_kick()        ((void)0)
#endif
/* chip_wdt_arm(s): s = 1..255 starts the watchdog with about s seconds, if the chip has one; s = 0 starts
 * nothing. Returns 1 if a watchdog runs after the call. */
#ifndef chip_wdt_arm
#define chip_wdt_arm(s)        ((void)(s), 0)
#endif
/* chip_emmc_clock_on(): clock and block reset of the eMMC host; on DW MSHC also the phase of the drive clock. */
#ifndef chip_emmc_clock_on
#define chip_emmc_clock_on()   ((void)0)
#endif
/* chip_emmc_glue(): DWC_mshc only, after its reset: vendor area; card detect, where the SoC does not tie it. */
#ifndef chip_emmc_glue
#define chip_emmc_glue()       ((void)0)
#endif
/* chip_reset(): asks for a reset of the whole system; the caller waits for it in an endless loop. The request to the ROM
 * (contract 5.3) was written to RAM just before: a CPU with a store buffer has to empty it first, hence the barrier. */
#ifndef chip_reset
#ifdef __riscv
#error "a RISC-V chip names its reset request: chip_reset() in hooks.h"
#endif
#define chip_reset() do { \
        __asm__ volatile ("dsb" : : : "memory"); \
        wr32(0xE000ED0Cu, 0x05FA0004u);     /* Cortex-M: AIRCR = VECTKEY | SYSRESETREQ */ \
    } while (0)
#endif
/* board_id(): board id for the identity check of a firmware; 0 = every board. board_medium() has no default: the
 * storage medium (1, 2 or 3, one that this build has) when the information block names none. A build with eMMC and NOR
 * searches the other one after it. */
#ifndef board_id
#define board_id()             KW_BOARD_ID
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
#if KW_BL1_SIG_REQUIRED && !KW_BL1_HAS_SIG
#error "KW_BL1_SIG_REQUIRED needs a bl1_sig_check() named in hooks.h or board.h"
#endif

/* Everything below runs on the core that the ROM started, in Thread mode with interrupts masked, on BL1's
 * own stack. Results: 0 = done, -1 = failed, unless stated. */

uint32_t bl1_crc32(const void *p, uint32_t len);    /* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; serves the watchdog every 4 KiB */
void bl1_delay_ms(uint32_t ms);                     /* at least ms milliseconds at the clock BL1 has set; serves the watchdog once per ms */
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* bl1_lib.c; the compiler may call it too */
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
extern uint32_t bl1_wdt;                /* watchdog seconds for a trial start: request, else KW_BL1_TRIAL_WDT_S; 0 = none */
extern uint8_t bl1_blk[512];            /* the one block buffer: a header block, then a state block */

/* Medium layer (bl1_dev.c). */
extern uint8_t dev_medium;              /* the medium opened last (KW_MEDIUM_*) */
int  dev_open(uint32_t medium);         /* KW_MEDIUM_*: start it from reset, whatever the ROM left; -1 absent or not built in */
int  dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);  /* n blocks from block blk of slot 3 / 4 (0 = stream) */
/* Stores the changed state block held in bl1_blk: eMMC writes the whole block 1 of the slot, NOR programs
 * the 4 bytes at offset off of it (bits only clear). The caller reads back. */
int  dev_mark(uint32_t slot, uint32_t off);
void dev_close(void);                   /* before the jump: eMMC CMD0; stream: sends 'K' */

/* eMMC device (emmc_card.c). area = 0 user area, 1 or 2 boot area; selected when it changes (CMD6 + CMD13). */
int  emmc_init(void);                   /* host reset, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock */
int  emmc_read(uint32_t area, uint32_t lba, uint8_t *dst);          /* one block; after any error once more from a new emmc_init() */
/* One block: CMD23 (reliable) + CMD25, or CMD24; then CMD13. Never repeated; after an error the device is
 * started again from reset, because a refused block can leave it in the receive state. */
int  emmc_write(uint32_t area, uint32_t lba, const uint8_t *src);
void emmc_done(void);                   /* CMD0 */

/* eMMC host (emmc_dw.c or emmc_sdhci.c). cmd = an HC_CMD* word of that host's header. */
int  host_init(void);                   /* never waits for DAT0 */
int  host_clock(uint32_t div);
int  host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp);
int  host_read512(uint8_t *dst);        /* data phase of HC_CMD17 */
int  host_write512(const uint8_t *src); /* data phase of HC_CMD24 / HC_CMD25, waits for the end of programming */

/* SPI NOR (nor.c) on the SPI controller of this chip (KW_SPI in chip.cmake; ph_spi.c drives a PLACEHOLDER IP). */
int  nor_init(void);                    /* 0xAB, 0x66, 0x99, then up to 500 ms for "not busy" */
void nor_read(uint32_t off, uint8_t *dst, uint32_t len);
int  nor_program(uint32_t off, const uint8_t *src, uint32_t len);   /* 0x06, 0x02 inside one 256-byte page, waits up to 20 ms */
void spi_init(void);
void spi_cs(uint32_t on);
uint32_t spi_xfer(uint32_t tx);

/* Own recovery stream (stream.c, only with KW_BL1_STREAM) on the UART of this chip
 * (KW_UART in chip.cmake; ph_uart.c drives a PLACEHOLDER IP). */
void uart_init(void);
void uart_putc(uint32_t c);
int  uart_getc(uint32_t ms);            /* 0..255, or -1 after at least ms milliseconds; serves the watchdog */
void stream_open(void);                 /* UART on */
int  stream_read(uint32_t blk, uint8_t *dst);   /* block blk, asked for with '?' */
#endif
