/* Simulated SPI NOR flash chip of 256 KiB behind the callbacks of kw/spinor.h.
 *
 * Behaves like a real part where it matters to a driver and a file system: programming can only clear bits, needs a write
 * enable first and wraps inside a 256-byte page; erase works on whole 4 KiB sectors. It can also lose power in the middle of
 * a program or erase. It is never busy. The chips of the devicetree driver are in nor_chip_model.h. */
#ifndef SPI_NOR_MODEL_H
#define SPI_NOR_MODEL_H

#include <stdint.h>

#define NOR_SIZE (256u * 1024u)

struct norsim {
    uint8_t mem[NOR_SIZE];
    uint8_t cmd, wel, selected, present;
    uint8_t hdr[4];
    uint32_t n, addr;
    long ops_left;              /* program/erase operations until power fails */
    int dead;                   /* power is gone: the chip ignores everything */
    uint32_t violations, programs, erases, max_page_run;
};

/* The callbacks; ctx: a struct norsim. */
void norsim_select(void *ctx, int on);
void norsim_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len);
/* A new chip: erased, on the bus, with power for ever. */
void norsim_reset(struct norsim *s);

#endif /* SPI_NOR_MODEL_H */
