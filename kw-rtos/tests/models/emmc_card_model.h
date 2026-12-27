/* Behavioural model of an eMMC device (JESD84-B51), for the models of host controllers and for a test that stands in for one.
 * It knows no controller: a controller model passes on every command, every data block and what it drives on the bus, and
 * asks for the level of DAT0. The model does what the standard says, whatever the driver above expects.
 *
 * Every call takes the virtual time `now_us` and none lets time pass. Rules that the host breaks are counted, never fatal:
 * emmc_card_violations(). Where the standard is silent, the comments say what the model does.
 *
 * Not modelled: boot operation mode, RPMB contents, HPI, locking, write protection groups, DDR, HS200 and HS400. */
#ifndef EMMC_CARD_MODEL_H
#define EMMC_CARD_MODEL_H

#include <stdint.h>
#include "kw_sim_model.h"

#define EMMC_CHUNK_BLOCKS   16u                 /* blocks of one piece of the pool */
#define EMMC_CHUNK_BYTES    (EMMC_CHUNK_BLOCKS * 512u)
#define EMMC_CHUNKS_MAX     1024u               /* most pieces of a pool */
#define EMMC_CACHE_BLOCKS   64u                 /* blocks of the volatile cache: 256 kbit */
#define EMMC_LOG_MAX        256u

/* Kind of a response, the result of emmc_card_cmd(). */
enum { EMMC_RSP_NONE, EMMC_RSP_48, EMMC_RSP_136 };

/* States, the numbers of the device status bits 12:9. INA: the device answers nothing until its power goes. */
enum { EMMC_IDLE, EMMC_READY, EMMC_IDENT, EMMC_STBY, EMMC_TRAN, EMMC_DATA, EMMC_RCV, EMMC_PRG, EMMC_DIS, EMMC_BTST, EMMC_SLP,
       EMMC_INA };

/* The part. */
struct emmc_card_cfg {
    uint32_t sec_count;             /* blocks of the user area */
    uint8_t *pool;                  /* storage is sparse: pieces of EMMC_CHUNK_BYTES are taken from here at the first write; a
                                     * block that was never written reads 0x00 */
    uint32_t pool_chunks;           /* pieces in the pool, up to EMMC_CHUNKS_MAX. A write beyond them is a violation */
    uint8_t  boot_mult;             /* BOOT_SIZE_MULT: each boot area has 256 blocks times this */
    uint8_t  rev;                   /* EXT_CSD_REV */
    uint8_t  device_type;           /* DEVICE_TYPE */
    uint8_t  byte_addressed;        /* 1: addresses are bytes (a part of at most 2 GiB) */
    uint8_t  rst_n_function;        /* RST_n_FUNCTION: only 1 makes the device obey RST_n */
    uint8_t  has_cache;
    uint8_t  native_4k;             /* 1: 4 KiB sectors without emulation: no single-block commands */
    uint8_t  boot_wp;               /* bit n: boot area n + 1 is write protected, whatever BOOT_WP [173] says */
};

/* Faults, all off after emmc_card_init(). A test changes them at any time. "n-th": counted from now, 0 is the next one; -1
 * is off, and a fault that has happened switches itself off. */
struct emmc_card_fault {
    uint32_t cmd1_busy_polls;       /* so many CMD1 are answered "not ready"; 0xFFFFFFFF: all */
    uint32_t busy_us;               /* length of every busy phase; 300 after the init */
    uint32_t silent_us;             /* no answer to anything for so long after power-on (ramp of the supply); without
                                     * emmc_card_power_cycle() it counts from the first call with a time */
    int32_t  rsp_crc_cmd;           /* the n-th command is executed, its response has a bad CRC. No effect on CMD1, whose
                                     * response has none */
    int32_t  silent_cmd;            /* the n-th command arrives with a bad CRC: not executed, no answer, status bit 23 later */
    int32_t  rd_crc_block;          /* the n-th block that the device sends is corrupted on the way */
    int32_t  wr_crc_block;          /* the n-th block that the host sends is corrupted on the way */
    int32_t  power_cut_block;       /* the power goes while the device programs the n-th block that the host sends; it is back
                                     * with emmc_card_power_cycle() */
    int32_t  range_err_cmd;         /* the n-th CMD17, 18, 24 or 25 is answered with ADDRESS_OUT_OF_RANGE, without data */
    uint32_t lost_block;            /* 1 + the number of a block, in whatever area, that a power cut has left unreadable: the device
                                     * takes the read and sends nothing, until the block is written; 0: none */
    uint8_t  absent;                /* 1: nothing is fitted */
    uint8_t  stuck_prg;             /* so many of the next programming phases never end; 0xFF: all. A reset ends one */
    uint8_t  switch_error_index;    /* every CMD6 for this byte of EXT_CSD fails with SWITCH_ERROR; 0: off */
    uint8_t  ignore_rst_n;          /* 1: the pin is not wired */
    uint8_t  flush_fails;           /* 1: every flush of the cache ends with the general error, status bit 19 */
    uint8_t  flush_loses;           /* 1: the next flush with something to store does so, and what was cached is lost */
    uint8_t  not_ready;             /* so many of the next CMD13 in the transfer state are answered without READY_FOR_DATA */
    uint8_t  broken_line_mask;      /* bit n: DATn is stuck: every block on a width that uses it is corrupted */
};

/* One line of the log. */
struct emmc_card_event {
    uint64_t us;
    uint32_t arg;                   /* command: its argument */
    uint32_t hz;                    /* clock after the event */
    uint8_t  what;                  /* 0 to 63: a command, whether it was answered or not; EMMC_EV_* */
    uint8_t  rsp;                   /* command: EMMC_RSP_* */
    uint8_t  width, hs;             /* bus after the event */
};
#define EMMC_EV_BUS    0x80u        /* emmc_card_bus() */
#define EMMC_EV_RST_N  0x81u        /* a pulse on RST_n, obeyed or not */
#define EMMC_EV_POWER  0x82u        /* emmc_card_power_cycle() */

/* The device. A test uses the members above the line; the rest belongs to the model. */
struct emmc_card {
    struct emmc_card_fault fault;
    /* NULL, or called at the start of every command, before a fault is looked at: a test arms faults here, or disturbs. */
    void (*hook)(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg);
    void *hook_arg;
    const char *what;               /* the last violation, NULL: none */
    struct emmc_card_event log[EMMC_LOG_MAX];   /* the first events since emmc_card_log_clear(), oldest first */
    uint32_t nlog;                  /* events since then, also those that found no room */
    uint32_t commands[64];          /* commands since then, by index */
    struct emmc_card_event before;  /* hz, width, hs: the bus at that moment */
    /* ---------------------------------------------------------------------------------------------------------------- */
    const struct kw_sim_env *env;
    struct emmc_card_cfg cfg;
    uint8_t  ext_csd[512];
    uint32_t cid[4], csd[4];
    uint64_t now, on_since, busy_until;
    uint32_t violations;
    uint32_t hz;
    uint8_t  width, hs;
    uint8_t  powered, on_known;
    uint8_t  state;
    uint8_t  busy, stuck;           /* DAT0 is low; this phase has no end */
    uint8_t  clock_moved, slow_set; /* the clock changed while busy; it was set to 400 kHz or less since the last command */
    uint8_t  fresh;                 /* neither CMD0 nor CMD1 since the power came */
    uint64_t clock_since;           /* the clock has its rate since then */
    uint64_t quiet_since;           /* end of the last transaction: a response, a block, a busy phase */
    uint16_t rca;
    uint32_t latched;               /* error bits for the next R1 */
    uint32_t cmd1_arg;
    uint32_t otp_done;              /* bit n: one-time bits of cell n are programmed */
    uint32_t count;                 /* argument of the CMD23 before this command */
    uint8_t  count_valid, count_told;   /* the host knows that CMD23 succeeded */
    uint8_t  xfer_csd, xfer_rel, xfer_wp, xfer_drop, xfer_single;
    uint8_t  area;                  /* of the transfer */
    uint32_t next, left;            /* block; blocks to go, 0xFFFFFFFF: until CMD12 */
    uint32_t erase_from, erase_to;
    uint8_t  erase_step;
    uint8_t  forbid_area;           /* emmc_card_forbid() */
    uint32_t forbid_lo, forbid_hi;
    uint32_t nchunks;
    uint32_t chunk[EMMC_CHUNKS_MAX];        /* area << 28 | number of the piece */
    uint32_t ncached;               /* what the medium still holds of blocks that are only in the cache, oldest first */
    uint32_t cached[EMMC_CACHE_BLOCKS];
    uint8_t  old[EMMC_CACHE_BLOCKS][512];
};

/* ---- set-up ---------------------------------------------------------------------------------------------------------- */
/* Power-on state of a part, nothing written yet, faults off, log empty. cfg is copied, its pool must stay. */
void emmc_card_init(struct emmc_card *c, const struct emmc_card_cfg *cfg);
/* The parts of the test plan, as emmc_card_init():
 *   'A'  5.1 part of 30,535,680 blocks, sector addressed, boot areas of 1,024 blocks, HS 52 MHz, no RST_n, no cache
 *   'B'  4.41 part of 1 GiB, byte addressed, HS at 26 MHz, no boot areas, no reliable write
 *   'C'  A with power classes: 52 MHz needs 1 (8 bit) or 3 (4 bit), 26 MHz 2 */
void emmc_card_fixture(struct emmc_card *c, char part, uint8_t *pool, uint32_t pool_chunks);
/* The 512 bytes of EXT_CSD as the device holds them: byte 183 is the width in force, though CMD8 reads it as 0. A test may
 * patch what the init computed, before the first command. */
uint8_t  *emmc_card_ext_csd(struct emmc_card *c);
/* CSD and CID, four words each: [3] = bits 127:96 ... [0] = bits 31:0. May be patched likewise. */
uint32_t *emmc_card_csd(struct emmc_card *c);
uint32_t *emmc_card_cid(struct emmc_card *c);
/* What the medium and the cache hold of a block, area 0 to 2, without a command. poke: a violation when the pool is full. */
void emmc_card_peek(const struct emmc_card *c, uint32_t area, uint32_t block, uint8_t out[512]);
void emmc_card_poke(struct emmc_card *c, uint32_t area, uint32_t block, const uint8_t in[512]);

/* ---- the bus, for a controller model --------------------------------------------------------------------------------- */
/* What the controller drives from now on: card clock in Hz (0: stopped), data lines in use (1, 4, 8), high-speed timing. */
void emmc_card_bus(struct emmc_card *c, uint32_t hz, uint8_t width, uint8_t hs);
/* One command. Returns EMMC_RSP_*. 48-bit response: resp[0] = its 32 payload bits, the others 0. 136 bits: resp[3] = bits
 * 127:96 ... resp[0] = bits 31:0 of CID or CSD. *crc_ok = 0: the CRC7 of the response is wrong, always so for CMD1, whose
 * response has neither a CRC nor the command index; the index of a 136-bit response is no command index either. */
int  emmc_card_cmd(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4], int *crc_ok, uint64_t now_us);
/* The next block that the device sends. 1; 0: it sends none; -1: the block has arrived, but its CRC16 is wrong. */
int  emmc_card_read_block(struct emmc_card *c, uint8_t out[512], uint64_t now_us);
/* The next block that the host sends; only while DAT0 is high, since the device is busy after every block. Returns the CRC
 * status: 2 accepted, 5 CRC error (this block and the rest are dropped: CMD12), 0 none: the device takes no data. */
int  emmc_card_write_block(struct emmc_card *c, const uint8_t in[512], uint64_t now_us);
/* 1: the device holds DAT0 low. It lets go only while the card clock runs. */
int  emmc_card_dat0_low(struct emmc_card *c, uint64_t now_us);
/* A pulse on RST_n. */
void emmc_card_rst_n(struct emmc_card *c, uint64_t now_us);

/* ---- the test ---------------------------------------------------------------------------------------------------------- */
/* Power off and on: volatile settings, cache and state are gone. */
void emmc_card_power_cycle(struct emmc_card *c, uint64_t now_us);
void emmc_card_log_clear(struct emmc_card *c);
/* No write, erase, trim or discard may touch the blocks [lo, hi) of this area from now on, whatever the driver believes; lo == hi:
 * all may. One range at a time. */
void emmc_card_forbid(struct emmc_card *c, uint32_t area, uint32_t lo, uint32_t hi);
/* The host has kept back the transfer that its last CMD23 has announced, and says so here: the next command may be another one. The
 * device drops the count then (JESD84-B51: it holds for the very next command), and without this it is a violation. */
void emmc_card_no_transfer(struct emmc_card *c);
/* Rules that the host has broken so far; c->what names the last one:
 *   - CMD17, 18, 24, 25, 35 or 36 with an address behind the end of the selected area, or a CMD23 count that runs over it. The
 *     device answers as the standard says, ADDRESS_OUT_OF_RANGE, but a driver has to know better
 *   - a range of an erase whose end lies before its start; CMD36 or 38 out of order
 *   - what emmc_card_forbid() names
 *   - a command or a block without a clock; a clock above 400 kHz before the end of CMD3, or above what the timing in
 *     EXT_CSD [185], DEVICE_TYPE and TRAN_SPEED allow
 *   - a block on another width or timing than the device was switched to (it is corrupted, too)
 *   - a command other than CMD12 and CMD13, or a block, while DAT0 is low; a clock that was stopped or changed while DAT0
 *     was low. Allowed is one sequence, for a device that is stuck: the clock is set to 400 kHz or less, and CMD0 follows as
 *     the next command
 *   - a clock that was stopped or changed within 8 clocks of a transaction
 *   - the first CMD0 or CMD1 after power-on within 1 ms or 74 clocks of the start of the clock
 *   - a command between CMD23 and CMD18 or CMD25, unless the host saw the CMD23 fail
 *   - CMD1 that is repeated with another argument; CMD0 with an argument
 *   - CMD6 for a byte that is read-only or can be programmed once only; for byte 179 in the write-byte mode, or naming other
 *     bits than 2:0 (the boot source); selecting the RPMB
 *   - a reliable write on a device without EN_REL_WR
 *   - a command that changes a device for good and that no host here has a use for: CMD4, 15, 26 to 29, 42, 56, those of the
 *     manufacturers (60 to 63), and CMD38 with an argument other than 0, 1 and 3
 *   - a write that found the pool full */
uint32_t emmc_card_violations(const struct emmc_card *c);

/* ---- as a model without registers -------------------------------------------------------------------------------------- */
/* For a host that creates its models by description (tests/emu); a controller model gets the object as link[0]. The card is
 * the first member. */
struct emmc_card_model {
    struct emmc_card card;
    uint8_t pool[256u * EMMC_CHUNK_BYTES];
};
/* cfg->param[0]: the part, 'A' to 'C'; 0 is 'A'. Violations are also reported to the host of the model. */
void emmc_card_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_desc emmc_card_model_desc;

#endif /* EMMC_CARD_MODEL_H */
