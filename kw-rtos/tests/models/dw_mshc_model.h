/* Behavioural model of the Synopsys DesignWare Mobile Storage Host Controller ("DW MSHC", releases 2.10a and 2.70a) with one
 * eMMC device behind it. It follows the databook text as the published manuals of several chips repeat it, not the driver.
 *
 * Where those texts leave something open the model takes the reading that is harder for a driver, and says so with [A]:
 *   - the error bit of a response is visible before Command Done
 *   - TXDR follows the level of the FIFO during the whole write, also behind the last word and while the device is busy
 *   - a clock command with wait_prvdata_complete is not taken while the device holds DAT0 low
 *   - Data Transfer Over does not come behind a data error (a switch)
 *   - after a transfer that was broken off the internal DMA needs BMOD.SWR or the reset of the controller, not only DMA_RESET
 *
 * Not modelled: boot mode, auto-stop, SDIO, CE-ATA, UHS, the card threshold registers, 64-bit descriptors, card detection. */
#ifndef DW_MSHC_MODEL_H
#define DW_MSHC_MODEL_H

#include "emmc_card_model.h"
#include "kw_regfile.h"

#define DW_MODEL_REGS       27u
#define DW_MODEL_FIFO_MAX   4096u
#define DW_MODEL_LOG        128u

/* Bits of `options`, and of cfg->param[4]. */
#define DW_MODEL_TXDR_NEEDED    0x01u   /* TXDR only while words are missing, instead of the plain level */
#define DW_MODEL_DTO_ON_ERROR   0x02u   /* Data Transfer Over comes behind a data error, too */
#define DW_MODEL_HLE_STICKY     0x04u   /* the start bit goes on reading 1 when a command was dropped with HLE */
#define DW_MODEL_IDMAC64        0x08u   /* HCON[27]: the internal DMA is the one with 64-bit addresses */
#define DW_MODEL_RESP_LATE_OFF  0x10u   /* the error bit of a response and Command Done come together */
#define DW_MODEL_FBE_IDLE       0x20u   /* a bus error at the last block of a read, in a FIFO that holds a whole block, leaves
                                         * the data path idle, and nothing in RINTSTS tells of it [A] */

struct dw_mshc_model {
    /* ---- what a test may change at any time ---- */
    uint32_t verid, data_width, fifo_depth;     /* VERID, HCON[9:7], words; the last one before the first transfer */
    uint32_t options;                           /* DW_MODEL_* */
    uint32_t cclk_in;                           /* Hz */
    uint32_t start_us, cmd_us, block_us;        /* until the start bit clears, a command ends, a block begins */
    struct {
        uint32_t drop_after, drops;     /* behind `drop_after` commands, the next `drops` are dropped with HLE */
        uint32_t clk_drop_after, clk_drops;     /* the same for clock commands */
        uint32_t stuck;                 /* so many of the next start bits never clear, clock commands included */
        uint32_t stuck_resets;          /* so many of the next resets never end */
        uint32_t rint;                  /* raised once: by the next command (bits 1, 6, 8), or at data block `rint_block` of the
                                         * next transfer (bits 7, 9, 11, 13, 15), 0 being the first */
        uint32_t rint_block;
        uint32_t no_start;              /* 1: the data of the next read never starts, and nothing is said about it */
        uint32_t fbe;                   /* 1: the next descriptor fetch ends with a bus error. The internal DMA then does nothing
                                         * until the reset of the controller, CTRL bit 0 */
        uint32_t no_own;                /* 1: the internal DMA finds the next descriptor without OWN */
    } fault;
    /* ---- what a test may look at ---- */
    uint32_t cmds[DW_MODEL_LOG], ncmds;         /* command words that reached the card interface, oldest first */
    uint32_t clk_cmds;                          /* clock commands that took effect */
    uint32_t issued;                            /* writes of the start bit */
    uint32_t resets, fifo_resets, dma_resets;   /* writes of the bits of CTRL */
    uint32_t htos, clock_stops;                 /* HTO; stalls of a transfer by a full or empty FIFO */
    uint32_t des0[16], des1[16], ndesc;         /* descriptors of the last transfer */
    uint32_t dma_blocks, pio_words;
    /* ---- private ---- */
    const struct kw_sim_env *env;
    struct emmc_card *card;
    struct kw_regfile regs;
    uint32_t val[DW_MODEL_REGS];
    uint32_t irq;
    uint32_t rint, idsts, resp[4];
    uint64_t reset_until;
    uint32_t sh_div, sh_ena;            /* the clock registers as the card clock domain has them */
    uint8_t  pending, sticky, stuck, dropped;   /* a start waits to be taken; the start bit reads 1 for another reason */
    uint64_t take_at;
    uint8_t  running;                   /* command on the wire: 1 before the early error bit, 2 before Command Done */
    uint64_t cmd_at;
    uint32_t cmd, early, late;          /* command word; RINTSTS bits of both moments */
    uint8_t  data;                      /* the data path: 0 idle, 1 read, 2 write, 3 hangs behind an error, 4 the DMA has died */
    uint8_t  fetched, dma, stalled, stopped, crc_bad, sending;
    uint8_t  halted, torn;              /* the internal DMA: behind a bus error; behind a transfer that was broken off */
    uint32_t bytes_left;                /* that the card side has still to move */
    uint32_t host_words;                /* that the host side has still to move */
    uint32_t block_no, fill;            /* number of the block; words of it that have passed */
    uint64_t block_at, moved_at, stall_at;
    uint8_t  block[512];
    uint32_t fifo[DW_MODEL_FIFO_MAX], head, count;
    uint32_t desc, buf, buf_left, des[4];
    uint64_t rst_low_at, rst_high_at;
    uint8_t  ticking;
};

extern const struct kw_sim_model_ops dw_mshc_model_ops;
extern const struct kw_sim_model_desc dw_mshc_model_desc;
/* Power-on state. cfg->irq[0]: the interrupt line. link[0]: the struct emmc_card. param[], each 0 for the default in
 * brackets: [0] cclk_in in Hz (104,000,000); [1] VERID (0x5342270A); [2] HCON data width (1 = 32 bits); [3] FIFO depth in
 * words (32); [4] options (0); [5] to [7] start_us (1), cmd_us (2), block_us (2). */
void dw_mshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The card clock that reaches the device now, in Hz; 0: stopped. */
uint32_t dw_mshc_model_hz(const struct dw_mshc_model *m);

#endif /* DW_MSHC_MODEL_H */
