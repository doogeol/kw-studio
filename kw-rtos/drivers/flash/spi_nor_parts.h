/* SPI NOR flash: what the makers do differently, as data, and the arithmetic of protected ranges. Private to the driver and
 * to the file nor_parts.c of a board.
 *
 * A PART is an ID with a number (KW_NOR_* of kw/dt-bindings/spi_nor.h); a FAMILY is everything that the driver does
 * differently for a group of parts. An entry is written only from a data sheet that was read.
 *
 * A board with a chip that is not in the table of the driver has a file boards/<board>/nor_parts.c:
 *
 *     #include "flash/spi_nor_parts.h"
 *     const struct spi_nor_part kw_board_nor_parts[] = { { { 0xAA, 0xBB, 0x17 }, 0xC0, NOR_FAMILY_BOARD | 0, 0 } };
 *     const uint32_t kw_board_nor_nparts = 1;
 *     const struct spi_nor_family kw_board_nor_families[] = { { .sr = NOR_QE_31H, ... } };
 */
#ifndef DRV_SPI_NOR_PARTS_H
#define DRV_SPI_NOR_PARTS_H

#include <stdint.h>
#include <kw/dt-bindings/spi_nor.h>

/* ---- families ------------------------------------------------------------------------------------- */
/* 16 bytes. All zero: a chip without anything special, on one line. */
struct spi_nor_family {
    uint8_t sr;         /* NOR_QE_* | NOR_R3_* | NOR_DC_*: how the status registers are written */
    uint8_t prot;       /* NOR_P_*: protected range and signs of failure; 0: no protection; and without a
                         * quad enable bit only status register 1 is ever read */
    uint8_t units;      /* NOR_U_*: individual locks */
    uint8_t seal;       /* NOR_L_*: locks of the status registers */
    uint8_t sec;        /* NOR_SEC(): security registers */
    uint8_t sec2;       /* chip address of security register 0 >> 12 | (bit of its lock in SR2) << 4 */
    uint8_t misc;       /* NOR_M_* | (bytes of the unique ID / 8) */
    uint8_t guard[3];   /* bits of register 1, 2 (Macronix: CR) and 3 that kw_flash_sreg() never changes. Those of the first
                         * two are also the bits that must read as remembered before anything is written */
    uint8_t t_w, t_pp;  /* longest status write and page program, ms */
    uint8_t t_4k;       /* longest 4 KiB erase, 10 ms */
    uint8_t t_64k;      /* longest 64 KiB erase, 100 ms; all four at the worst temperature grade of the data sheet */
    uint8_t mhz;        /* highest clock of 0Bh and of the commands, */
    uint8_t mhz4;       /* of 3Bh, 6Bh and EBh with the default number of dummy clocks, 0: the chip lacks
                         * them; both at the lowest supply voltage */
};

/* sr: where the quad enable bit is, and how registers 1 and 2 are written. */
#define NOR_QE_NONE     0x00u   /* no quad enable bit known: never four lines */
#define NOR_QE_S1B6     0x01u   /* Macronix: SR1 bit 6. SR1 alone: 01h + 1 byte; CR (read by 15h): 01h + SR1 + CR */
#define NOR_QE_31H      0x02u   /* SR2 bit 1. SR1: 01h + 1 byte; SR2: 31h. Puya clears bits of SR2 at the 01h */
#define NOR_QE_01W      0x03u   /* SR2 bit 1. Always 01h + SR1 + SR2: one byte would clear SR2 */
#define NOR_QE_MASK     0x03u
/* sr: the third register. */
#define NOR_R3_NONE     0x00u
#define NOR_R3_11H      0x04u   /* read by 15h, written by 11h */
#define NOR_R3_31H      0x08u   /* read by 15h, written by 31h (P25Q16H) */
#define NOR_R3_CR2      0x0Cu   /* second byte of 15h, third byte of 01h (MX25R) */
#define NOR_R3_MASK     0x0Cu
/* sr: a NON-VOLATILE bit that changes the number of dummy clocks of EBh, which is not used while it is set. */
#define NOR_DC_SR2      0x10u   /* SR2 bit 4 (GD25Q16E) */
#define NOR_DC_SR3      0x20u   /* SR3 bit 0 (GD25Q32E, 64E, 128E, 64H) */
/* prot */
#define NOR_P_A         0x01u   /* ranges by rule A: 3 bits, top or bottom, steps of 4 KiB, complement */
#define NOR_P_B         0x02u   /* rule B: 4 bits, steps of 64 KiB; the bottom bit (CR bit 3) can be set once */
#define NOR_P_VOL       0x04u   /* 50h: a status write that lasts until the next reset */
#define NOR_P_FAIL2     0x08u   /* SR2 bit 2 after a program or erase: it failed */
#define NOR_P_FAILB     0x10u   /* 2Bh bits 5 and 6: it failed */
/* units */
#define NOR_U_WPS       0x01u   /* SR3 bit 2 selects them: 36h, 39h, 3Dh, 7Eh, 98h */
#define NOR_U_DPB       0x02u   /* after 68h (2Bh bit 7 = 1): E0h and E1h with FOUR address bytes, 7Eh, 98h */
/* seal */
#define NOR_L_SRL       0x01u   /* until power-off: SR2 bit 0 */
#define NOR_L_SRP       0x02u   /* until power-off: SR2 bit 0 = 1 with SR1 bit 7 = 0; cleared first, because 1, 1 is for ever */
#define NOR_L_PERM      0x04u   /* for ever: SR1 bit 7, then SR2 bit 0 */
/* sec: form, number of registers (0 to 3), log2 of their size */
#define NOR_SEC_REGS    0x01u   /* 48h, 42h, 44h */
#define NOR_SEC_OTP     0x02u   /* a mode of the chip: B1h, C1h; lock 2Fh */
#define NOR_SEC(form, n, lg) ((uint8_t)((form) | (n) << 2 | (lg) << 4))
/* misc */
#define NOR_M_PP38      0x04u   /* quad program 38h (address on four lines, too) instead of 32h */
#define NOR_M_PAGE      0x08u   /* 81h erases 256 bytes */
#define NOR_M_FASTCE    0x10u   /* C7h (erase the whole chip) ends within one second */
#define NOR_M_DP        0x20u   /* register 3 bit 7 is non-volatile and makes 81h erase 512 bytes: no 81h while it is set */

/* ---- parts ---------------------------------------------------------------------------------------- */
struct spi_nor_part {   /* 6 bytes */
    uint8_t id[3];
    uint8_t part;       /* KW_NOR_* */
    uint8_t family;     /* number in the table of the driver, or NOR_FAMILY_BOARD | index in kw_board_nor_families[] */
    uint8_t flags;      /* NOR_PF_* */
};
#define NOR_FAMILY_BOARD 0x80u
#define NOR_PF_SHARED_ID 0x01u  /* other parts have the same ID */
#define NOR_PF_SUBSET    0x02u  /* the entry to take for that ID when nobody names the part */

/* Parts of the board, searched before those of the driver; numbers 0xC0 to 0xFF. Empty unless the board defines all three. */
extern const struct spi_nor_part kw_board_nor_parts[];
extern const uint32_t kw_board_nor_nparts;
extern const struct spi_nor_family kw_board_nor_families[];

/* Entry for the part with this number (KW_NOR_*), or with part = 0 for this ID; NULL: none. The caller compares the ID of an
 * entry that was found by its number. Any context. */
const struct spi_nor_part *spi_nor_find_part(const uint8_t id[3], uint32_t part);
/* The family of an entry. Any context. */
const struct spi_nor_family *spi_nor_family_of(const struct spi_nor_part *p);

/* ---- ranges of the block protection bits ----------------------------------------------------------- */
/* Rule A and rule B put the same thing into different register bits. Here it is a CODE: bits 3 to 0 the number n of the
 * protection field, bit 4 from the bottom of the chip, bit 5 steps of 4 KiB, bit 6 complement. Rule B has n and bit 4. */
#define NOR_C_BOTTOM    0x10u
#define NOR_C_4K        0x20u
#define NOR_C_CMP       0x40u

/* Range that a code protects on a chip of `size` bytes: [r[0], r[1]), 0, 0 for none. rule_b: 0 rule A, 1 rule B. */
void spi_nor_bp_range(uint32_t size, uint32_t rule_b, uint32_t code, uint32_t r[2]);
/* The code whose range is exactly want, or a negative number. got: that range, else the smallest one that contains want.
 * bottom: rule B only: NOR_C_BOTTOM or 0, the state of the bit that this function must not ask to change. */
int spi_nor_bp_find(uint32_t size, uint32_t rule_b, uint32_t bottom, const uint32_t want[2], uint32_t got[2]);

#endif /* DRV_SPI_NOR_PARTS_H */
