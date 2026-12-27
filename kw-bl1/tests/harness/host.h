/* kw-bl1 host tests: what the parts of the harness offer each other and the tests.
 *
 * The unchanged sources of BL1 are compiled with KW_HOST_TEST: every register access arrives in bus.c, which hands it
 * to the model of the device at that address; RAM is two arrays; a jump, a reset request or a power cut leaves
 * bl1_main() by longjmp. The models are strict: whatever a real device would punish or the contract forbids (a FIFO
 * read when it is empty, an erase, a write outside a tried word) fails the test at once.
 *
 * A test: opt_default(), use_medium(), put_image() into the slots, rom_block() as the ROM leaves it, run(), expect_*().
 * run() itself checks after every start what must always hold: see check_after() in bus.c. */
#ifndef HOST_H
#define HOST_H
#include <kw/bl1.h>
#include "options.h"

/* ---- result of a test (main.c) ---- */
void t_case(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* counts a case, names it in failures */
void t_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define CHECK(cond, ...) do { if (!(cond)) t_fail(__VA_ARGS__); } while (0)

/* ---- options ---- */
void opt_default(void);                 /* the reference board; also resets the knobs of all models */
int  use_medium(uint32_t medium);       /* 1 eMMC boot areas, 2 eMMC user area, 3 NOR; 0 = not in this build */
int  use_trials(uint32_t n);            /* 0 = not in this build */

/* ---- one start of BL1 (bus.c) ---- */
enum { OUT_JUMP = 1, OUT_RESET, OUT_ROUNDS, OUT_CUT, OUT_HANG, OUT_BACK };
struct run {
    int out;                            /* OUT_*: how bl1_main() was left */
    uint32_t entry;                     /* OUT_JUMP: argument of bl1_jump() */
    uint32_t rounds;                    /* calls of board_fail_signal(): 0 = started in the first round */
    uint32_t max_rounds;                /* set by a test: leave with OUT_ROUNDS after so many */
    uint32_t r0, r1;                    /* what BL1 finds in its registers */
    uint32_t starts;                    /* starts whose RAM was checked, over the whole program */
};
extern struct run run_;
extern uint8_t code_ram[], data_ram[];
struct kw_share *share(void);
void rom_block(uint32_t medium, uint32_t bl1_slot, uint32_t bl1_how, uint32_t flags);   /* information block of the ROM */
void run_part(void (*part)(void));      /* like run(), with a function of the test that calls functions of BL1; OUT_BACK */
uint32_t device_accesses(void);         /* register accesses of this start: "refused" means that this number stays */
/* The judge: an access that no guard should have let through, to a place of a medium or to RAM. It is a failure, ends the start
 * and is counted by itself, so that a test can tell it from a wrong reject code (tests/tools/test_guard_mutants.py). */
void forbidden(const char *what, uint32_t a, uint32_t b, uint32_t c) __attribute__((noreturn));
extern uint32_t forbidden_accesses;
extern uint32_t only_slot;              /* payload may be read from this slot only; 0 = from both */
void seal_block(void);                  /* renews its CRC after a test changed a field */
void request(uint32_t cmd);             /* a valid request; without a call the words hold garbage */
void run(void);
void expect_start(uint32_t slot, uint32_t how);
void expect_rejects(uint32_t slot3, uint32_t slot4);
void expect_reset(uint32_t rounds);     /* reset request after so many fruitless rounds */
double now_ms(void);                    /* time in this start, at the fastest polling the chip can do */

/* What happened, in order. Reads and writes name the slot and the block inside it. */
enum { EV_READ = 1, EV_WRITE, EV_FIX, EV_OPCODE };
struct ev { uint8_t kind, slot; uint16_t n; };
extern struct ev ev[];
extern uint32_t ev_n;
void ev_add(uint32_t kind, uint32_t slot, uint32_t n);
uint32_t ev_count(uint32_t kind, uint32_t slot);        /* slot 0 = any */
int  ev_find(uint32_t from, uint32_t kind, uint32_t slot, uint32_t first, uint32_t last);   /* index, -1 = none */

void cut_power(void) __attribute__((noreturn));         /* a model: the supply is gone; run() returns OUT_CUT */

/* ---- storage and images (mkimg.c), written from the contract, not from the sources ---- */
uint32_t le32(const uint8_t *p);
void     put32(uint8_t *p, uint32_t v);
uint32_t crc(const void *p, uint32_t n);
uint8_t *slot_ptr(uint32_t medium, uint32_t slot);
struct img {
    uint32_t version, size, load, entry, chip, board, sig_size;
    int confirmed, trial, tried;        /* state record; tried = number of tried words set, from the first on */
};
struct img good_image(uint32_t version);                /* accepted by the BL1 under test, no state word set */
void put_image(uint32_t medium, uint32_t slot, const struct img *im);
void put_trial_pair(uint32_t medium, uint32_t slot, int tried);         /* version 2 on trial in slot, version 1 confirmed */
void put_confirmed_pair(uint32_t medium);               /* version 5 in slot 3, version 4 in slot 4: slot 3 has to start */
void set_state(uint8_t *slot, int confirmed, int trial, int tried);     /* state record bound to the slot's header */
void reseal(uint8_t *slot);             /* new header CRC after a change of the header */
uint32_t tried_words(uint32_t medium, uint32_t slot);
void erase_slot(uint32_t medium, uint32_t slot);        /* head of the slot 0xFF */
extern uint32_t storage_medium;         /* medium of the last access of BL1 */
/* The device models reach the storage through these. A read has to lie in slot 3 or 4. One more block is allowed, on the NOR and
 * directly after the header block of a slot: the one 0x80000 away from it, where a flash that is smaller than the slots shows the
 * same header again. It is no event: nothing of a slot is read. A write changes one tried word and nothing else. */
const uint8_t *storage_read(uint32_t medium, uint32_t area, uint32_t off);
uint8_t *storage_write(uint32_t medium, uint32_t area, uint32_t off, const uint8_t *data, uint32_t len);
uint32_t storage_offset(uint32_t medium, uint32_t slot);                /* place of a slot inside its medium */
void storage_save(uint32_t medium);     /* for storage_changed(): bytes of slot offsets [from, to) that changed since */
uint32_t storage_changed(uint32_t medium, uint32_t slot, uint32_t from, uint32_t to, uint32_t *outside);

/* ---- eMMC device (model_emmc.c) behind one of the hosts (model_dw.c, model_sdhci.c) ---- */
enum { CUT_NONE, CUT_BEFORE, CUT_GARBAGE, CUT_OLD, CUT_NEW, CUT_AFTER };
enum { ST_IDLE, ST_READY, ST_IDENT, ST_STBY, ST_TRAN, ST_DATA, ST_RCV, ST_PRG };
#define FOR_EVER 0xFFFFFFFFu
struct emmc_knobs {
    int absent;
    uint32_t ready_after;               /* CMD1 answers "busy" so many times */
    uint32_t silent_first;              /* the first commands of all get no answer: the supply still rises */
    int by_byte;                        /* byte addressing instead of sectors */
    int says_other;                     /* CMD1 always names the wrong kind of address: "byte" for sectors and the reverse */
    uint32_t blocks;                    /* a smaller device: every area ends after so many; 0 = the size of its array */
    int no_cmd23;                       /* CMD23 is refused: 1 no answer, 2 an answer with OUT_OF_RANGE, 3 with ERROR */
    int misalign_ok;                    /* by_byte, and it delivers a block at an address that is no multiple of 512 */
    uint32_t bit30_lost_at;             /* the n-th "ready" answer to CMD1, which has no CRC, arrives without bit 30 */
    int dat0_stuck;                     /* DAT0 stays low for ever, CMD0 or not */
    uint32_t host_dead;                 /* from the n-th command of a start on the controller has no clock: registers read as 0 */
                                        /* and take nothing; 1 = always */
    uint32_t lost_at;                   /* the n-th command of a start gets no answer, */
    int lost_done;                      /* 0: the device did not see it, 1: it executed it and the answer was lost */
    uint32_t mute;                      /* the device executes this command (its index), but the answer never arrives */
    uint32_t hle_at;                    /* DW only: the host does not take the n-th command (HLE) */
    uint32_t bad_read_at, bad_reads;    /* the block reads from the n-th on fail, so many of them */
    int bad_read_kind;                  /* 0: wrong data CRC, 1: no data come, 2: start bit missing, 3: end bit wrong */
    int bad_read_whole;                 /* and yet every bit of the data is right: only the error says not to use them */
    uint32_t bad_answer_at;             /* the device executes the n-th command and the host reports its answer as damaged, */
    int bad_answer_kind;                /* 0: CRC (only a command whose answer has one), 1: end bit */
    uint32_t switch_error_at;           /* the n-th CMD6 changes nothing and sets SWITCH_ERROR; FOR_EVER = every one */
    uint32_t protect;                   /* slot whose state block is write protected */
    int protect_rcv;                    /* a refused block leaves the device in the receive state */
    uint32_t refuse;                    /* so many blocks get a negative CRC status */
    int drop_writes;                    /* a write is acknowledged and not stored */
    uint32_t write_ms;                  /* time to program a block; 0 = well below 1 ms, FOR_EVER = it never ends */
    int cut;                            /* CUT_*: power cut at the first write */
};
extern struct emmc_knobs emmc_k;
/* Of this start. inits = controller set-ups (calls of the clock hook), bad_answers = how often bad_answer_at acted, wait_until =
 * no command before this time: the supply rises after a set-up. */
struct emmc_seen {
    uint32_t cmds, last, reads, writes, inits, bad_answers, switches, ready, idx[64];
    double wait_until;
    uint32_t asked;                     /* CMD17 that the device got, in whatever state; a test may set it to 0 */
    struct { uint32_t area, arg; int data; } ask[16];   /* the first of them: the area selected, and whether data followed */
};
extern struct emmc_seen emmc_seen;
extern const int emmc_host_is_dw;
void emmc_power_on(void);
void emmc_leave(int state, uint32_t area, uint32_t busy);       /* what a warm reset cut off: state, area, clocks of busy */
int  emmc_state(void);
void emmc_set_up(void);                 /* a host: the clock hook of the chip ran */
#define EMMC_SLOW    1u                 /* the card clock runs with the divider for identification */
#define EMMC_74CLK   2u                 /* the device got 74 clocks before this command */
#define EMMC_FAST    4u                 /* the card clock runs with the divider for the transfer */
int  emmc_cmd(uint32_t idx, uint32_t arg, uint32_t *resp, uint32_t flags);      /* 1 = an answer */
int  emmc_block_out(uint8_t *dst);      /* data of CMD17: 0 good, else 1 + bad_read_kind; 2 = nothing comes */
int  emmc_block_in(const uint8_t *src); /* data of CMD24 / 25: 1 = positive CRC status */
void emmc_clock(void);                  /* a few card clocks */
int  emmc_dat0_low(void);
int  emmc_host_dead(void);              /* the knob host_dead acts */
int  emmc_bad_answer(int has_crc);      /* a host asks after each answer: 1 = report it as damaged */
void host_model_start(void);            /* the controller as the ROM left it: clock on, odd set-up, old bits set */
uint32_t host_model_rd(uint32_t off, uint32_t size);
void host_model_wr(uint32_t off, uint32_t size, uint32_t v);

/* ---- SPI NOR and its controller (model_nor.c) ---- */
struct nor_knobs {
    uint32_t size;                      /* a smaller part, which repeats its contents; 0 = 1 MiB */
    int absent;
    uint32_t protect;                   /* slot in which programs are ignored */
    int one_program;                    /* a unit whose program was cut takes no second one */
    int spi_dead;                       /* the controller never finishes a byte; its registers read 1: all ones, 2: 0 */
    uint32_t stall_at;                  /* it never finishes the n-th byte of a start, until it is switched off */
    uint32_t bad_block;                 /* the same with the last byte of this block of 512, at every read; 0 = none */
    int deep;                           /* starts in deep power-down */
    uint32_t busy_ms;                   /* starts with an erase running; FOR_EVER is possible */
    int prog_busy;                      /* a program never ends */
    int cut;                            /* CUT_BEFORE, CUT_GARBAGE (the first cut_bits bits are cleared), CUT_AFTER */
    uint32_t cut_bits;
};
extern struct nor_knobs nor_k;
extern uint32_t nor_programs, spi_bytes, spi_programs_at;       /* of this start; the last is the number of the byte 0x06 */
void nor_start(void);
void nor_tool_wrote(uint32_t off, uint32_t len);        /* a provisioning tool erased and wrote this range */
uint32_t spi_model_rd(uint32_t off);
void spi_model_wr(uint32_t off, uint32_t v);

/* ---- UART with the sender of the recovery stream (model_uart.c) ---- */
struct uart_knobs {
    const uint8_t *file;                /* image file, 0 = nobody sends */
    uint32_t len;
    uint32_t first_ms, gap_ms;          /* time before the first byte of a block, and before its 100th */
    uint32_t stop_after;                /* silent from this byte of the file on, 0 = never */
    uint32_t stale;                     /* bytes 0x55 in the receiver that nobody asked for; FOR_EVER = it never runs dry */
};
extern struct uart_knobs uart_k;
extern char uart_out[];                 /* what BL1 sent */
extern uint32_t uart_out_n, uart_asked; /* its length, and the number of '?' in it */
void uart_start(void);
int  uart_sending(void);                /* a byte is on its way out */
uint32_t uart_model_rd(uint32_t off);
void uart_model_wr(uint32_t off, uint32_t v);

/* ---- watchdog and time (model_wdt.c) ---- */
struct wdt_seen { uint32_t armed_s, calls; };   /* seconds of the last arming (0 = never), calls of kw_wdt_arm() */
extern struct wdt_seen wdt_seen;
extern uint32_t kicks_seen;             /* calls of kw_wdt_feed(), cleared by a test */
void wdt_start(void);
void wdt_access(void);                  /* one register access */

/* ---- hooks ---- */
extern uint32_t fixes_ran;              /* bit n: the entry of the fix-up table that starts at ROM version n */
extern uint32_t sig_calls;

/* ---- the tests, one function per line of the test plan ---- */
void t1_vectors(void);      void t2_selection(void);    void t3_order(void);    void t4_power_cut(void);
void t5_mark_fails(void);   void t6_limits(void);       void t7_info(void);     void t8_fixups(void);
void t9_emmc(void);         void t10_nor(void);         void t11_ram(void);     void t12_stream(void);
void t13_return(void);      void t14_watchdog(void);    void t15_guards(void);   void t16_nothing_through(void);
#endif
