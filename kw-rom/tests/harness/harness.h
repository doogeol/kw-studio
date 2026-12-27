/* Host tests: what the harness offers to the tests. Read this file first, then any test_*.c.
 *
 * The unchanged C files of the ROM run on this computer. Every register access of the ROM reaches host_rd() / host_wr() in
 * bus.c and from there a model of the device; every RAM address reaches an array. A test
 *   1. calls world_new(): empty media, healthy devices, no request, no watchdog;
 *   2. puts images on the media (mkimg.h) and changes the settings below;
 *   3. calls boot(), which runs rom_main() until it jumps, asks for a reset or has gone round start.max_rounds times;
 *   4. looks at the result in `run`.
 *
 * What must hold in every scenario is not repeated in the tests. bus.c checks it after each boot(): the RAM outside
 * the loaded image is untouched (test plan T9), a started image is in RAM byte for byte as on its medium, the
 * information block has a good CRC, the request was consumed before the first access to a device, soc_early_init() was
 * called before it, the eMMC is idle after CMD0, no byte is on its way in the UART, a watchdog never fired. Until
 * soc_emmc_clock_on() was called, the eMMC host is a block without a clock. The models check the drivers in the same way: a
 * write command, a register that is locked, a FIFO read while it is empty and the like are failures of whichever test caused them.
 *
 * Model time counts CPU cycles at the reset clock. Each access takes KW_DT_POLL_CYCLES, the least a turn of a poll loop
 * takes, so a bound of the ROM lasts at least as long as here. CRC and delay add their time in bus.c. */
#ifndef HARNESS_H
#define HARNESS_H
#include <kw/rom.h>

/* --- Counting and reporting (main.c) --- */
void t_case(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* begins a case: its name for messages */
void t_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* reports a failure of the current case */
#define CHECK(cond, ...) do { if (!(cond)) t_fail(__VA_ARGS__); } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* --- Time --- */
#define US(n) ((uint64_t)(n) * (KW_DT_RESET_HZ / 1000000u))
#define MS(n) ((uint64_t)(n) * (KW_DT_RESET_HZ / 1000u))
#ifdef KW_DT_DW_MSHC_INPUT_HZ
#define HOST_INPUT_HZ KW_DT_DW_MSHC_INPUT_HZ
#elif defined KW_DT_DWCMSHC_INPUT_HZ
#define HOST_INPUT_HZ KW_DT_DWCMSHC_INPUT_HZ
#else
#define HOST_INPUT_HZ 0
#endif
#define CARD_INPUT_HZ (HOST_INPUT_HZ ? HOST_INPUT_HZ : KW_DT_RESET_HZ)     /* what the dividers of the eMMC host divide */
extern uint64_t now;                    /* cycles since the start of this boot() */
void pass(uint64_t cycles);             /* lets time go by; a watchdog may fire */

/* --- Media --- */
#define BOOT_AREA_SIZE 0x80000u         /* the least contract 3.1 asks for */
#define USER_AREA_SIZE 0x200000u
#define NOR_SIZE       0x100000u
extern uint8_t boot_area[2][BOOT_AREA_SIZE], user_area[USER_AREA_SIZE], nor_mem[NOR_SIZE];
uint8_t *slot_at(uint32_t medium, uint32_t slot);       /* first byte of slot 1..4 on a storage medium: contract 3 */

/* --- Settings; world_new() sets the defaults given here --- */
struct start {                          /* chip, board and what survived the reset */
    int      cold;                      /* 1: power-on. 0: warm reset, the eMMC device stays as card.warm says */
    uint32_t req[3];                    /* RAM at 36..47 before the start; 0xA5A5A5A5 */
    uint32_t reset_reason;              /* 0 */
    uint32_t media;                     /* board_media(); the order of the board under test */
    uint32_t board;                     /* board_id(); 0 */
    int      strap_rounds;              /* the strap is set in the first n rounds; 0 */
    int      stream_allowed;            /* 1 */
    int      max_rounds;                /* 1: give up when nothing started in the first round */
    uint32_t only_slot;                 /* reads behind the state block are allowed in this slot only; 0 = in every slot.
                                         * But block 2 where the header has a block number that is a multiple of 512 (contract 3.1) */
};
enum { FAULT_GARBLED = 1, FAULT_LOST, FAULT_BIT31, FAULT_BIT30 };    /* answer damaged; no answer; that bit of the answer
                                         * to CMD1 wrong, which no CRC protects */
enum { LATE_PRG = 1, LATE_NOT_READY };  /* CMD13 after a switch: still state prg; tran, but READY_FOR_DATA is 0 */
enum { BAD_CRC = 1, BAD_SILENT, BAD_SHORT };            /* block with a wrong CRC; no data; stops in the middle */
enum { WARM_IDLE, WARM_WRITING, WARM_SENDING };
struct card {                           /* eMMC device, model_emmc.c */
    uint32_t blocks;                    /* a smaller device: every area ends after so many; 0 = the size of its array */
    int      says_other;                /* CMD1 always names the wrong kind of address: "byte" for sectors and the reverse */
    int      absent;                    /* 0 */
    uint32_t supply_ms;                 /* silent for that long after the supply was switched on; 0 */
    uint32_t cmd1_polls;                /* "not ready" that many times; 2 */
    int      byte_addressed;            /* 0 = sector addressing */
    int      misalign_ok;               /* ... and it delivers a block at an address that is no multiple of 512; 0 = refused */
    uint32_t areas;                     /* boot areas the device has; 2 */
    int      warm;                      /* what the device was doing when the SoC was reset; WARM_IDLE */
    uint32_t warm_ms;                   /* WARM_WRITING: still busy for that long */
    uint32_t fault_at;                  /* the answer to command number n (from 1) of this start is damaged; 0 = never */
    int      fault;                     /* FAULT_* */
    uint32_t dies_at;                   /* silent for ever from command number n on; 0 = never */
    uint32_t mute;                      /* the device executes this command (its index), but the answer is always lost; 0 = none */
    int      bad;                       /* BAD_*: reads of one block fail ... */
    uint32_t bad_area, bad_lba, bad_times;      /* ... that often, then it is good again */
    uint32_t switch_errors;             /* the first n CMD6 end in SWITCH_ERROR; 0 */
    uint32_t switch_ms;                 /* a CMD6 keeps DAT0 low for that long; 0 = 0.1 ms */
    int      late;                      /* LATE_*: DAT0 is high after the first CMD6, but the device is not done; 0 */
    int      stuck_busy;                /* 1: DAT0 stays low after a CMD6 until CMD0; 2: it is low for ever */
};
struct host {                           /* eMMC host of the SoC, model_dw.c or model_sdhci.c */
    int      unclocked;                 /* the block has no clock: it reads 0 and forgets what is written */
    int      reset_stuck;               /* the controller never ends its reset */
    int      clock_stuck;               /* the card clock never starts */
    int      reset_twice;               /* erratum: only a second reset directly after the first one works */
    uint32_t hle_at;                    /* DW MSHC: command number n meets a hardware-locked error; 0 = never */
    uint32_t fifo_depth;                /* DW MSHC: words; 32 */
    int      card_detect_open;          /* DWC_mshc: the SoC did not tie the card detect input */
    int      glue;                      /* DWC_mshc: soc_emmc_glue() forces "card present" */
};
struct nor {                            /* SPI NOR and its controller, model_nor.c */
    uint32_t size;                      /* a smaller part, which repeats its contents; 0 = NOR_SIZE */
    int      absent;                    /* reads 0xFF */
    uint32_t busy_polls;                /* busy for that many status reads; 0 */
    int      addr4;                     /* 4-byte address mode until a reset */
    int      asleep;                    /* deep power-down until 0xAB */
    int      spi_dead;                  /* SPI_*: the controller never finishes a byte; 0 */
    uint32_t spi_stops_at;              /* it finishes none from byte number n of this start on; 0 = never */
    uint32_t spi_loses;                 /* it does not finish byte number n of this start, but those after it; 0 = none */
    uint32_t bad_block;                 /* every read of this block of 512 bytes ends before its last byte; 0 = none */
};
enum { SPI_READS_FF = 1, SPI_READS_0 }; /* what every register of a dead controller shows: 0 = no clock */
struct uart {                           /* sender of the recovery stream and the UART, model_uart.c */
    const uint8_t *file;                /* what it sends, 512 bytes for each '?'; 0 = nobody there */
    uint32_t len;
    uint32_t gap_at, gap_ms;            /* one pause before byte gap_at of the file; 0 ms */
    int      stale;                     /* a byte of an older transfer still waits in the receiver */
    int      tx_dead;                   /* the transmitter never gets ready */
};
enum { WDT_ABSENT, WDT_ARMABLE, WDT_FROM_RESET };
struct wdt {                            /* watchdog of the chip, model_wdt.c */
    int      kind;                      /* WDT_ABSENT */
    uint32_t period_ms;                 /* WDT_FROM_RESET: 50 */
};
extern struct start start;
extern struct card card;
extern struct host host;
extern struct nor nor;
extern struct uart uart;
extern struct wdt wdt, wdt_default;     /* wdt_default: what world_new() puts into wdt */
void world_new(void);

/* --- Result of the last boot() --- */
enum outcome { STARTED = 1, GAVE_UP, RESET_ASKED, STOPPED, RETURNED };      /* STOPPED: by the harness, after a failure */
struct run {
    enum outcome outcome;
    uint32_t table;                     /* argument of rom_jump() */
    uint32_t rounds;                    /* rounds that started nothing */
    uint64_t time;                      /* cycles until the end */
    uint32_t medium, slot, how;         /* what started; slot 0 = stream */
    uint8_t  reject[5];                 /* [1..4] */
    uint32_t early_inits, clock_ons;    /* calls of soc_early_init() and of soc_emmc_clock_on() */
    uint32_t arms, arm_s;               /* calls of kw_wdt_arm(), seconds of the last one */
    char     touched[32];               /* devices in the order of use: E eMMC host, N SPI, U UART; repeats left out */
    uint64_t touch_time[32];            /* when each of them was reached */
    uint32_t commands;                  /* eMMC commands sent to the device */
    uint32_t inits;                     /* how often the device was identified (CMD2) */
    uint32_t asked;                     /* CMD17 that the device got, in whatever state; a test may set it to 0 */
    struct { uint32_t area, arg; int data; } ask[16];   /* the first of them: the area selected, and whether data followed */
    uint32_t payload_blocks;            /* blocks behind the first 8 of a slot that were read; not the ROM's question whether a
                                         * NOR repeats its contents */
    char     answer[64];                /* what the ROM sent over the UART, 0x3F and others as they are */
    uint32_t answer_len;
    uint64_t kick_gap;                  /* longest time between two services of the watchdog */
};
extern struct run run;
#define SHARED ((struct kw_share *)(void *)data_ram)
extern uint8_t code_ram[KW_DT_CODE_RAM_SIZE], data_ram[KW_DT_DATA_RAM_SIZE];
extern uint32_t ram_checked;            /* scenarios whose RAM was compared (T9) */
enum outcome boot(void);
enum outcome boot_fault(void);          /* the same with rom_fault(), without the checks of boot() */

enum outcome boot_part(void (*part)(void));     /* the same with a function of the test, which calls functions of the ROM */
uint32_t device_accesses(void);         /* register accesses since the start: "refused" means that this number stays */

/* The judge of the media. The models ask it at every read of a block with the place that the device was told. A place outside of
 * the four slots, or outside of start.only_slot, is a forbidden access: a failure that ends the start and is counted by
 * itself, so that a test of the guards can tell it from a wrong reject code (tests/tools/test_guard_mutants.py). One more block
 * is allowed, on the NOR, directly after the header block of a slot: the one 0x80000 away from it, where a chip that is smaller
 * than the slots shows the same header again. */
void     judge_read(uint32_t medium, uint32_t area, uint32_t off);
void     forbidden(const char *what, uint32_t a, uint32_t b) __attribute__((noreturn));
extern uint32_t forbidden_accesses;

/* --- Shorthands of the tests --- */
void request(uint32_t cmd);             /* a valid request in RAM */
/* The image of that slot of that medium started, with that `how` and after that many rounds. */
void expect_start(uint32_t medium, uint32_t slot, uint32_t how, uint32_t rounds);
void expect_reject(uint32_t slot, uint32_t code);

/* --- Models: called by bus.c --- */
void     card_reset(void);              /* a reset of the SoC, or power-on */
void     card_end(void);                /* checks at the jump */
void     emmc_model_reset(void);
uint32_t emmc_rd(uint32_t off, uint32_t size);
void     emmc_wr(uint32_t off, uint32_t size, uint32_t v);
void     nor_model_reset(void);
uint32_t spi_rd(uint32_t off, uint32_t size);
void     spi_wr(uint32_t off, uint32_t size, uint32_t v);
void     nor_end(void);
void     uart_model_reset(void);
uint32_t uart_rd(uint32_t off, uint32_t size);
void     uart_wr(uint32_t off, uint32_t size, uint32_t v);
void     uart_end(void);                /* checks at the jump */
void     wdt_reset(void);
void     wdt_time(void);                /* time went by */
void     wdt_service(void);
int      wdt_running(void);

/* --- eMMC device as the two host models see it (model_emmc.c) --- */
enum { ANSWERED, NO_ANSWER_DUE, SILENT, GARBLED };
void     card_supply(int on);
void     card_clock(uint32_t hz);       /* 0 = stopped */
int      card_command(uint32_t idx, uint32_t arg, uint32_t *resp);
int      card_dat0_low(void);
void     card_missed(void);             /* the host dropped a command: the ROM must begin again with CMD0 */
const uint8_t *card_block(void);        /* 512 bytes of the CMD17 just answered */
int      card_block_bad(void);          /* BAD_* of this block, 0 = good */
void     card_block_sent(void);
#endif
