/* Behavioural model of SPI NOR flash chips, written from the data sheets and not from the table of the driver.
 *
 * It works clock by clock at the pins: the chip counts the clocks of its own command, so a controller that uses other
 * lines, another number of dummy clocks or a wrong address length gets what the real chip would give, and a violation. A
 * chip decodes only the commands it has. Every one-time bit that is set is counted. */
#ifndef NOR_CHIP_MODEL_H
#define NOR_CHIP_MODEL_H

#include "kw_sim_model.h"
#include "spi_slave.h"

/* What tells one part from another: a "personality". */
struct nor_chip_part {
    const char *name;
    uint8_t id[3];
    uint8_t kw_part;        /* KW_NOR_* */
    uint8_t shared;         /* other parts have this ID, and the driver takes another entry without kw,part */
    char maker;             /* W, G, P, M; 0: a chip that no table knows */
    uint8_t w31, w11, cr31; /* 31h writes SR2; 11h writes SR3; 31h writes the configuration register instead (P25Q16H) */
    uint8_t w01two;         /* 01h takes two bytes */
    uint8_t w01clear;       /* bits of SR2 that 01h with one byte clears */
    uint8_t lb0, nsec, sec0;    /* security registers: first lock bit in SR2, number, chip address of the first >> 12 */
    uint16_t secsz;
    uint8_t wps;            /* individual locks behind SR3 bit 2 */
    uint8_t fail2;          /* SR2 bit 2 reports a failure */
    uint8_t perm;           /* SR1 bit 7 with SR2 bit 0 locks for ever */
    uint8_t vol;            /* 50h */
    uint8_t page;           /* 81h */
    uint8_t uid;            /* bytes of 4Bh */
    uint8_t otp, dpb, cr2;  /* Macronix: OTP areas; 68h; configuration register 2 */
    uint8_t dc;             /* bit that changes the dummy clocks of EBh: 2 SR2 bit 4, 3 SR3 bit 0 */
    uint8_t mhz, mhz4;      /* highest clock; of the commands with two or four lines */
    uint8_t sfdp;           /* answers 5Ah: with the size that the chip has, whatever its ID says */
    uint8_t log2size;       /* 0: the capacity code of the ID */
    /* Longest times of the data sheet in milliseconds, page program in microseconds; 0: that sheet has not been read. */
    uint16_t max_w, max_pp_us, max_4k, max_64k;
};
extern const struct nor_chip_part nor_chip_parts[];
extern const uint32_t nor_chip_nparts;
/* Index of a part by its name; the program ends if there is none. */
uint32_t nor_chip_find(const char *name);

struct nor_chip {
    struct spi_slave pins;              /* first: a link of a controller model */
    const struct kw_sim_env *env;
    const struct nor_chip_part *p;
    uint8_t *mem;
    uint32_t size;

    /* cells that keep their value without power */
    uint8_t nv[3];                      /* status registers 1 to 3; Macronix: SR, CR, CR2 */
    uint8_t scur;                       /* Macronix security register, its stored bits */
    uint8_t sec[4][1024];
    uint8_t perm_locked;

    /* volatile */
    uint8_t vv[3];                      /* what the registers show */
    uint8_t lock[16 + 16 + 256];        /* individual locks */
    uint8_t wel, vol_en, otp_mode, reset_en, continuous, fail;
    uint64_t busy_until;
    uint64_t deaf_until;                /* behind the reset pair: the chip answers nothing */
    uint8_t busy_op;                    /* opcode at work */
    uint8_t before[3];                  /* registers before the status write at work */
    uint32_t busy_addr, busy_len;       /* bytes of the array at work */

    /* the command on the wire */
    uint8_t selected, op, decoded, phase;
    uint32_t hz;
    uint32_t nbits, addr, clocks;
    uint32_t shift;
    uint8_t alen, alines, dummy, dlines, dout, mode_byte;
    uint8_t in[260], out, outbits;
    uint32_t nin, nout;

    /* set by the test: times in microseconds, and what goes wrong */
    uint32_t t_w, t_pp, t_4k, t_64k, t_chip;
    uint32_t t_rst;                     /* recovery behind the reset pair */
    const uint8_t *sfdp;                /* 64 bytes that 5Ah gives instead of the true table; NULL: the true one */
    uint8_t absent;                     /* 1: all ones; 2: all zeros */
    uint8_t dead_busy;                  /* status 03h for ever */
    uint8_t no_wel;                     /* ignores 06h */
    uint8_t wp_low;                     /* the pin WP# is low */
    uint8_t fail_next;                  /* the next program or erase fails and says so where the chip can */
    uint32_t stuck_unit;                /* the individual lock of the unit at this address stays as it is; 0: none */
    uint32_t misread;                   /* the n-th read of a status register from now gives wrong bits; 0: none */
    uint8_t noise[3];                   /* bits of the three registers that read as 1 without being it */
    uint32_t cut;                       /* power of the CONTROLLER is cut at the n-th clock from now; 0: never */
    uint32_t cut_work;                  /* ... or directly behind the start of the n-th program, erase or status write; 0: never */
    uint8_t cut_low;                    /* the chip select stays low then */
    uint8_t cut_busy;                   /* the chip was at work at that moment, however long ago that is on the clock */
    uint8_t dead;                       /* the controller is cut off: nothing reaches the chip until nor_chip_reboot() */
    uint32_t tear;                      /* status write at work at a power cut: 0 new, 1 old, 2 one register old, 3 garbage */
    uint32_t seed;
    uint32_t forbid_lo, forbid_hi;      /* nor_chip_forbid() */
    uint8_t sec_judged, sec_allowed;    /* nor_chip_allow_sec() */

    /* counters */
    uint32_t one_time_sets, sr_writes, violations, cycles;
    uint32_t torn_array, torn_sr;       /* power cycles that met a program or an erase of the array, a status write at work */
    uint32_t count[256];                /* commands by opcode */
    uint32_t writes;                    /* programs, erases and status writes that the chip was told to do, refused ones, too */
    uint32_t bad_mode_bytes;            /* EBh with a mode byte other than FFh */
};
extern const struct kw_sim_model_desc nor_chip_model_desc;
/* A new chip, erased, with power. cfg->param[0]: index into nor_chip_parts[]; param[1] = 1: the array keeps what it holds;
 * cfg->link[0]: its array, 1 << (capacity code) bytes. */
void nor_chip_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Power off and on. What the chip was doing at this moment, or at the moment of the cut before it, is torn. */
void nor_chip_power_cycle(struct nor_chip *c);
/* The controller is alive again after a cut; the chip kept its power. If the chip select was held low the cycle goes on. */
void nor_chip_reboot(struct nor_chip *c);
/* 1 if a byte of [off, off + len) is write-protected now. */
int nor_chip_protected(const struct nor_chip *c, uint32_t off, uint32_t len);
/* Protected range of the block protection bits, stored (volatile_too = 0) or in force. */
void nor_chip_range(const struct nor_chip *c, int volatile_too, uint32_t r[2]);
int nor_chip_busy(const struct nor_chip *c);
/* What nobody may do from now on, whatever the driver believes; each is a violation. lo == hi: every address may be written.
 * These always are: an address, or the extent of a command, behind the end of the chip, which the chip takes for one at its
 * start; an erase whose address is not on its unit. */
void nor_chip_forbid(struct nor_chip *c, uint32_t lo, uint32_t hi);     /* a program or an erase in [lo, hi) */
void nor_chip_allow_sec(struct nor_chip *c, uint32_t registers);        /* a command to a security register whose bit is 0 here */
/* One byte on one line, for a test that drives the pins itself. */
uint8_t nor_chip_byte(struct nor_chip *c, uint8_t tx);

#endif /* NOR_CHIP_MODEL_H */
