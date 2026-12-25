/* Driver xspmi: the SPMI controller "kw,placeholder-spmi". THE IP IS INVENTED: it describes no real chip. It exists as the
 * register model tests/models/xspmi_model.c, so that the class can be tested, and as the pattern for the driver of a real
 * controller. */
#ifndef DRV_XSPMI_H
#define DRV_XSPMI_H

#include <stdint.h>
#include <kw/drivers/spmi.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* ---- registers: 32 bits wide, offsets from res.base ----------------------------------------------------- */
#define XSPMI_CTRL      0x00u           /* RW */
#define XSPMI_CTRL_EN       KW_BIT(0)
#define XSPMI_CTRL_IE       KW_BIT(1)   /* interrupt while EN and DONE are set */
#define XSPMI_CMD       0x04u           /* WO: the write starts the sequence */
#define XSPMI_CMD_BYTE      KW_MASK(7, 0)   /* the command byte as on the wire */
#define XSPMI_CMD_SID       KW_MASK(11, 8)  /* number of the slave or of the group */
#define XSPMI_CMD_GROUP     KW_BIT(12)
#define XSPMI_CMD_ABORT     KW_BIT(16)  /* written alone: ends a running sequence at once, without DONE. The only write that
                                         * is allowed while BUSY */
#define XSPMI_ADDR      0x08u           /* RW, 16 bits: register address of the extended and long forms */
#define XSPMI_WDATA0    0x0Cu           /* RW, 4 words: bytes 0 to 15 to write, byte 0 in bits 7:0 of the first */
#define XSPMI_RDATA0    0x1Cu           /* RO, 4 words: the bytes read, in the same order */
#define XSPMI_STATUS    0x2Cu
#define XSPMI_ST_DONE       KW_BIT(0)   /* W1C: the sequence is finished */
#define XSPMI_ST_BUSY       KW_BIT(1)   /* RO */
#define XSPMI_ST_ACKBIT     KW_BIT(2)   /* RO: the answer to a write or a command; valid with DONE */
#define XSPMI_ST_RDERR      KW_BIT(3)   /* RO: wrong parity in what was read, or nobody has answered; valid with DONE */

/* The data of a device: at most "data-words" of the binding, which a firmware reserves for a loadable driver. */
struct xspmi_data {
    struct kw_spmi_bus bus;             /* first: the class part */
    struct kw_drv_wait wait;
    kw_drv_spin_t irq_lock;             /* STATUS, CMD and what follows: shared with the handler */
    uint32_t status;                    /* STATUS of the finished sequence, valid after the wait */
    uint8_t  on;                        /* clock on, IP enabled. Changed with both locks held; either one is enough to read it */
};

#endif /* DRV_XSPMI_H */
