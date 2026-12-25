/* Behavioural model of the Synopsys DWC_mshc in its SDHCI-compatible mode (host version 4 off), with an eMMC device behind it
 * (emmc_card_model.h). It follows the text of the SD Host Controller standard and of the DWC registers, whatever the driver
 * does, and knows of the device only responses, blocks, CRC results and the level of DAT0.
 *
 * Commands and blocks take the time that they need at the card clock, counted in whole microseconds. The registers are
 * bytes, so every width reaches them; a command is launched by the write of byte 0x0F.
 *
 * Where the standard leaves something open the model takes the reading that is harder for a driver ("strict"):
 *   - an error of a command holds Command Inhibit (CMD) until the reset of the CMD line, an error of the data phase holds
 *     Command Inhibit (DAT) until the reset of the DAT line;
 *   - the levels of DAT3 to DAT0 in the present state are wrong until 40 us after the reset of a line has ended;
 *   - the reset of everything clears the vendor area, too;
 *   - with the status enable of the data time-out off the controller goes on waiting.
 *
 * Not modelled, and a violation when used: SDMA, ADMA3, 64-bit ADMA2, automatic commands, host version 4, tuning, preset values,
 * stop at block gap. */
#ifndef DWCMSHC_MODEL_H
#define DWCMSHC_MODEL_H

#include "emmc_card_model.h"
#include "kw_sim_model.h"

#define DWCMSHC_MODEL_SIZE 0x1000u      /* bytes of the register block */
#define DWCMSHC_MODEL_LOG  128u

/* kw_sim_model_cfg.param[]. dwcmshc_model_defaults() fills in all of them. */
enum {
    DWCMSHC_P_VERSION,                  /* host controller version: 5 */
    DWCMSHC_P_CAPS,                     /* capabilities, low word. Bit 19: ADMA2 is there */
    DWCMSHC_P_TMCLK,                    /* clock of the data time-out in Hz: 50 MHz */
    DWCMSHC_P_VENDOR,                   /* offset of the vendor area, which 0xE8 states: 0x500; 0: there is none */
    DWCMSHC_P_FLAGS,                    /* DWCMSHC_PF_* */
    DWCMSHC_P_STABLE_US,                /* the internal clock needs so long to become stable: 5 */
    DWCMSHC_P_CORE_HZ,                  /* base clock of the divider: 200 MHz. See core_hz below */
};
#define DWCMSHC_PF_PIN_OPEN  0x01u      /* the card-detect pin is not tied: "no card" unless the test level replaces it */
#define DWCMSHC_PF_NEED_PLL  0x02u      /* the card clock runs only with PLL Enable */
#define DWCMSHC_PF_NO_RST    0x04u      /* the vendor area lacks the two bits of the reset pin */
#define DWCMSHC_PF_NO_POINTER 0x08u     /* the vendor area is there, but the pointer at 0xE8 reads 0 */

/* Faults, all 0 after the init. A test changes them at any time. */
struct dwcmshc_model_fault {
    uint8_t  reset_stuck;               /* bits of Software Reset that never read 0 again */
    uint8_t  inhibit_stuck;             /* 1: Command Inhibit (CMD) reads 1 whatever happens */
    uint8_t  clock_stuck;               /* 1: the internal clock never becomes stable */
    uint8_t  complete_too;              /* 1: Command Complete comes together with a command time-out */
    uint8_t  tout_too;                  /* 1: Data Timeout Error comes together with Transfer Complete */
    uint8_t  lost_xfer;                 /* 1: Transfer Complete never comes */
    uint16_t force_cmd;                 /* error status bits that end the next data command at its response, then 0 */
    uint16_t force_data;                /* the same at its first block */
};

/* One launched command. */
struct dwcmshc_model_cmd {
    uint32_t xfer;                      /* transfer mode | command << 16 as in force */
    uint32_t arg;
    uint32_t sd_hz;                     /* card clock */
    uint16_t nie, eie, nsig, esig;      /* enables */
    uint16_t blksz, blkcnt;
};

struct dwcmshc_model {
    struct dwcmshc_model_fault fault;
    /* NULL, or the present rate of the base clock; else param[DWCMSHC_P_CORE_HZ]. The bus asks with its lock held: the
     * function calls other models only. */
    uint32_t (*core_hz)(void *arg);
    /* NULL, or 0 while the clocks of the block are gated: an access is a violation then. */
    int (*clocked)(void *arg);
    void *clock_arg;
    struct dwcmshc_model_cmd log[DWCMSHC_MODEL_LOG];    /* the first commands since nlog = 0 */
    uint32_t nlog;                      /* commands since then */
    uint32_t resets[3];                 /* software resets: all, CMD line, DAT line */
    uint32_t rst_pulses;                /* pulses on the reset pin of the device */
    uint32_t dma_blocks, pio_blocks;    /* blocks moved */
    uint32_t vendor_writes;             /* writes into the vendor area */
    uint32_t desc[8][2];                /* descriptor lines of the last ADMA2 transfer */
    uint32_t ndesc;
    /* ---------------------------------------------------------------------------------------------------------------- */
    const struct kw_sim_env *env;
    struct emmc_card *card;
    uint32_t irq;
    uint32_t param[8];
    uint8_t  reg[DWCMSHC_MODEL_SIZE];   /* what the registers hold; status and present state are kept apart */
    uint16_t nis, eis;
    uint16_t nis_seen, eis_seen;        /* status bits that the driver has read since they were set */
    uint32_t bus_hz;                    /* what the pins of the card see */
    uint8_t  bus_width, bus_mode;
    uint8_t  level;                     /* of the interrupt line */
    uint8_t  swrst;                     /* reset bits that still read 1, until swrst_at */
    uint64_t swrst_at, stable_at;
    uint64_t levels_at;                 /* the levels of the data lines are valid from here on */
    uint64_t rst_low_at, rst_high_at;
    uint8_t  rst_low;
    uint8_t  cstate, dstate;            /* of the CMD line and of the DAT lines, see dwcmshc_model.c */
    uint64_t cmd_at, data_at, deadline, card_now;
    uint16_t cmd, mode;                 /* of the command in flight; mode: of the data phase */
    uint32_t arg;
    uint32_t left;                      /* blocks to go, 0xFFFFFFFF: until an abort */
    uint8_t  buf[512];
    uint32_t pos;                       /* bytes of the buffer that the driver has moved */
    uint32_t line_addr, line_left, seg_addr;
    uint8_t  line_end;
};

extern const struct kw_sim_model_ops dwcmshc_model_ops;
extern const struct kw_sim_model_desc dwcmshc_model_desc;
/* The usual parameters: version 5, 8 bits, ADMA2, TMCLK 50 MHz, vendor area at 0x500 with the reset pin, base clock 200 MHz.
 * irq and link stay as they are. */
void dwcmshc_model_defaults(struct kw_sim_model_cfg *cfg);
/* Power-on state. cfg->irq[0]: the interrupt line; param[]: DWCMSHC_P_*; link[0]: the struct emmc_card. */
void dwcmshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* What a register holds at the moment, without the side effects of a read. width: 1, 2 or 4. */
uint32_t dwcmshc_model_get(const struct dwcmshc_model *m, uint32_t off, uint32_t width);
/* Card clock on the pin in Hz, 0: stopped. */
uint32_t dwcmshc_model_sd_hz(const struct dwcmshc_model *m);

#endif /* DWCMSHC_MODEL_H */
