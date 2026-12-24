/* kw-rom: the one header of the ROM code (BL0): the numbers of the boot contract, the structures in RAM and on the
 * media, register access, the defaults of the chip and board hooks, and every function that crosses a file.
 * Every C file of src/ includes it first and nothing else but emmc_host.h.
 *
 * "contract n.m" in the comments of this project = clause n.m of the written boot contract, version 1.0, the only
 * thing the ROM shares with the BL1 and the firmware. A ROM is frozen at tape-out, so none of these numbers can
 * change for the chips that carry it. */
#ifndef ROM_H
#define ROM_H
#include <stddef.h>
#include <stdint.h>
#include <chip.h>                       /* numbers of the chip; the include path decides which one (cmake/chain.cmake) */
#include <board.h>
#include <hooks.h>                      /* hook functions of the chip, C only: assembly never sees them */

/* Boot contract 1.0: this project's own copy of the numbers. */
#define KW_IMG_MAGIC     0x474D494Bu
#define KW_IMG_TYPE_BL1  1u
#define KW_IMG_TYPE_FW   2u
#define KW_SLOT_BL1      0x10000u
#define KW_SLOT_FW       0x70000u
#define KW_K_CONFIRM     0x4B4F4B4Fu
#define KW_REQ_MAGIC     0x3151524Bu
#define KW_REQ_RECOVERY  0x10u
#define KW_REQ_ROUNDS    10u            /* rounds on the stream alone after a recovery request (contract 5.3) */
#define KW_INFO_F_REQ    0x01u
#define KW_INFO_F_RECOVERY 0x02u
#define KW_INFO_F_WDT    0x04u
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
void     host_fail_signal(void);        /* counts the rounds of rom_main(); leaves it by longjmp at the test's limit */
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
#define SHARE ((struct kw_share *)ram_ptr(KW_CHIP_DATA_BASE))

/* Bounds are counted polls. One millisecond = the polls the fastest poll loop can make at the reset clock,
 * so a bound never ends before its nominal time; a slower clock or bus only lengthens it. The delay loop is
 * counted in the same way with KW_CHIP_LOOP_CYCLES. */
#define KW_POLLS_PER_MS ((KW_CHIP_RESET_HZ / 1000u + KW_CHIP_POLL_CYCLES - 1u) / KW_CHIP_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_CHIP_RESET_HZ / 1000u + KW_CHIP_LOOP_CYCLES - 1u) / KW_CHIP_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)

/* Hooks of chip and board. hooks.h or board.h names the ones it implements by a macro of the same name;
 * the rest get these defaults, so a build can never contain a hook that is silently not called. What a hook must do:
 *   void chip_early_init(void)     first C call on core 0: clock gates and pins of the ROM's own devices; the reset
 *                                  clock stays
 *   uint32_t chip_reset_reason(void)  code of contract 5.2, 0 = unknown
 *   void chip_wdt_kick(void)       serves a running watchdog; called from every loop that can wait longer than 1 ms, those
 *                                  of the SPI and UART drivers included
 *   int chip_wdt_arm(uint32_t s)   s = 1..255: starts the watchdog with about s seconds if the chip has one; s = 0:
 *                                  starts nothing. 1 = a watchdog runs after the call, also one that runs from reset
 *   void chip_emmc_clock_on(void)  clock and block reset of the eMMC host; DW MSHC: also the drive-clock phase, which
 *                                  must not be zero because the driver uses the hold register
 *   void chip_emmc_glue(void)      DWC_mshc: vendor area (card type, pads) and card detect: where the SoC does not tie
 *                                  that input, Host Control 1 (0x28) = 0xC0 forces "card present"
 *   int chip_stream_allowed(void)  0 = the recovery stream was removed for ever (OTP)
 *   void chip_reset(void)          asks for a system reset
 *   uint32_t rom_floor(uint32_t type)  lowest rollback level accepted for an image type (contract 4.6)
 *   int rom_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
 *                                  0 = accept. h = the header as it was checked; sizes are h->payload_size and
 *                                  h->sig_size; sig_size 0 = no block, the hook decides
 *   int board_strap_recovery(void) 1 = a strap asks for the stream instead of storage; read in every round
 *   void board_fail_signal(void)   nothing could be started, or an exception in the ROM: LED, pin
 * Without a default, every board names: board_media() = order of the storage media, first in bits 7:0, 0 ends;
 * board_id() = board id for the identity check, 0 = unknown: any board passes. */
#ifndef chip_early_init
#define chip_early_init()      ((void)0)
#endif
#ifndef chip_reset_reason
#define chip_reset_reason()    0u
#endif
#ifndef chip_wdt_kick
#define chip_wdt_kick()        ((void)0)
#endif
#ifndef chip_wdt_arm
#define chip_wdt_arm(s)        ((void)(s), 0)
#endif
#ifndef chip_emmc_clock_on
#define chip_emmc_clock_on()   ((void)0)
#endif
#ifndef chip_emmc_glue
#define chip_emmc_glue()       ((void)0)
#endif
#ifndef chip_stream_allowed
#define chip_stream_allowed()  1
#endif
#ifndef chip_reset
#ifdef __riscv
#error "a RISC-V chip names its reset request: chip_reset() in hooks.h"
#endif
#define chip_reset()           wr32(0xE000ED0Cu, 0x05FA0004u)  /* Cortex-M: AIRCR = VECTKEY | SYSRESETREQ */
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

/* CRC-32 (IEEE 802.3, as zlib) of len bytes at p; len may be 0. Serves the watchdog every 4 KiB. */
uint32_t rom_crc32(const void *p, uint32_t len);
/* Waits at least ms milliseconds at the reset clock and at most twice as long (KW_CHIP_LOOP_CYCLES);
 * serves the watchdog once per millisecond. */
void rom_delay_ms(uint32_t ms);
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /* rom_lib.c; the compiler may call it too */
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
extern uint8_t rom_blk[512];            /* the one block buffer: a header block, then a state block */

/* Medium layer (rom_dev.c). */
int  dev_open(uint32_t medium);         /* KW_MEDIUM_*: start it from reset; -1 absent, dead or not built in */
/* Reads n blocks of 512 bytes from block blk of a slot (1..4; 0 = the stream) to dst (word aligned).
 * blk counts from the first block of the slot. The stream reads forward only. */
int  dev_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
void dev_close(void);                   /* before the jump: eMMC CMD0; stream: sends 'K' and lets it leave the line */

/* eMMC device (emmc_card.c) on the host of this chip. */
/* Host reset, supply ramp, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock. All of it twice for a device
 * that says "byte addressing", because nothing protects that answer. */
int  emmc_init(void);
/* One block of area 0 (user area), 1 or 2 (boot area): selects the area when it changes (CMD6 + CMD13), then
 * CMD17. After any error once more from a new emmc_init(). */
int  emmc_read(uint32_t area, uint32_t lba, uint8_t *dst);
void emmc_done(void);                   /* CMD0: device idle, user area selected */

/* eMMC host (emmc_dw.c or emmc_sdhci.c, the chip names one). cmd = an HC_CMD* word of that host's header. */
int  host_init(void);                   /* controller reset, power, identification clock; never waits for DAT0 */
int  host_clock(uint32_t div);          /* card clock divider in the IP's own encoding (chip constant) */
int  host_cmd(uint32_t cmd, uint32_t arg, uint32_t *resp);      /* waits for answer and end of busy; resp may be 0 */
int  host_read512(uint8_t *dst);        /* data phase of the HC_CMD17 just sent; dst word aligned */

/* SPI NOR (nor.c) on the SPI controller of this chip (PLACEHOLDER IP, ph_spi.c). */
int  nor_init(void);                    /* 0xAB, 0x66, 0x99, then up to 500 ms for "not busy"; -1 at once if the
                                         * controller does not finish a byte */
int  nor_read(uint32_t off, uint8_t *dst, uint32_t len);        /* 0x03; off + len <= 16 MiB; -1: controller stopped */
void spi_init(void);                    /* mode 0, 8 bits, a clock the reset clock allows */
void spi_cs(uint32_t on);               /* 1 = chip selected */
/* One byte out, one byte in: 0..255, or SPI_TIMEOUT when the controller has not finished it after 10 ms. A controller
 * without a clock reads as 0: a driver must wait for a bit that turns 1. Its loop serves the watchdog. */
#define SPI_TIMEOUT 0xFFFFFFFFu
uint32_t spi_xfer(uint32_t tx);

/* Recovery stream (stream.c) on the UART of this chip (PLACEHOLDER IP, ph_uart.c). */
void uart_init(void);                   /* line format of the chip table; empties the receiver */
/* The two waits for the transmitter are bounded by 10 ms each and serve the watchdog. */
void uart_putc(uint32_t c);             /* the byte is dropped if the UART never gets ready */
void uart_flush(void);                  /* returns when the stop bit of the last byte has left, FIFO and shifter empty */
int  uart_getc(uint32_t ms);            /* 0..255, or -1 after at least ms milliseconds; serves the watchdog */
void stream_open(void);                 /* UART on */
/* Block blk of the stream, asked for with '?'; blocks before it are received and dropped. */
int  stream_read(uint32_t blk, uint8_t *dst);
#endif
