/* Driver xi2c: the I2C controller "kw,placeholder-i2c". THE IP IS INVENTED: it describes no real chip. It exists as the
 * register model tests/models/xi2c_model.c, so that the class can be tested, and as the pattern for the driver of a real
 * controller. */
#ifndef DRV_XI2C_H
#define DRV_XI2C_H

#include <stdint.h>
#include <kw/drivers/i2c.h>
#include <kw/drv_os.h>
#include <kw/reg.h>

/* ---- registers: 32 bits wide, offsets from res.base ----------------------------------------------------- */
#define XI2C_CTRL       0x00u           /* RW */
#define XI2C_CTRL_EN        KW_BIT(0)   /* 0: engine and target role off, the lines released, all causes cleared */
#define XI2C_CTRL_IE        KW_BIT(1)   /* interrupt while EN and one of DONE ARB T_STOP T_RS T_ERR is set */
#define XI2C_CTRL_TGT_EN    KW_BIT(2)   /* answer to the addresses in OWN; an exchange that is running goes on without it */
#define XI2C_CTRL_TIE       KW_BIT(3)   /* interrupt while EN and one of T_ADDR T_RX T_TX is set: off while the clock is held */
#define XI2C_CTRL_WAKE      KW_BIT(4)   /* the comparison goes on without the input clock: an own address holds SCL and raises
                                         * the wake-up request of the chip */
#define XI2C_CLKDIV     0x04u           /* RW, 16 bits: SCL rate = input clock / (4 x (CLKDIV + 1)) */
#define XI2C_CLKDIV_MAX     0xFFFFu
#define XI2C_DATA       0x08u           /* RW, 8 bits, controller role: byte to send, byte received */
#define XI2C_CMD        0x0Cu           /* WO: exactly one bit per write; NACK goes with READ */
#define XI2C_CMD_START      KW_BIT(0)   /* START or repeated START, then DATA goes out as the address byte */
#define XI2C_CMD_WRITE      KW_BIT(1)   /* sends DATA */
#define XI2C_CMD_READ       KW_BIT(2)   /* receives a byte into DATA */
#define XI2C_CMD_STOP       KW_BIT(3)
#define XI2C_CMD_NACK       KW_BIT(4)   /* answer the byte with NACK: the last one of a message */
#define XI2C_CMD_RECOVER    KW_BIT(5)   /* 9 clock pulses, then STOP */
#define XI2C_CMD_ABORT      KW_BIT(6)   /* ends the running command at once, without DONE, and releases both lines. The
                                         * only write that is allowed while ACTIVE */
#define XI2C_STATUS     0x10u
#define XI2C_ST_DONE        KW_BIT(0)   /* W1C: the command is finished */
#define XI2C_ST_NACK        KW_BIT(1)   /* RO: the byte sent was not acknowledged; valid with DONE */
#define XI2C_ST_ARB         KW_BIT(2)   /* W1C: arbitration lost; the command has ended, the bus is somebody else's */
#define XI2C_ST_BUSBUSY     KW_BIT(3)   /* RO: between a START and a STOP, whoever made it */
#define XI2C_ST_SCLLOW      KW_BIT(4)   /* RO: somebody holds the clock line low */
#define XI2C_ST_ACTIVE      KW_BIT(5)   /* RO: a command is running */
/* Target role. SCL is held low while T_ADDR, T_RX or T_TX is set. */
#define XI2C_ST_T_ADDR      KW_BIT(8)   /* RO: own address seen; cleared by writing TACK */
#define XI2C_ST_T_READ      KW_BIT(9)   /* RO: direction of that exchange, 1 = the other controller reads */
#define XI2C_ST_T_RX        KW_BIT(10)  /* RO: a byte waits in TDATA; cleared by writing TACK */
#define XI2C_ST_T_TX        KW_BIT(11)  /* RO: the next byte is needed; cleared by writing TDATA */
#define XI2C_ST_T_STOP      KW_BIT(12)  /* W1C: STOP has ended the exchange */
#define XI2C_ST_T_RS        KW_BIT(13)  /* W1C: a repeated START has ended it */
#define XI2C_ST_T_ERR       KW_BIT(14)  /* W1C: START or STOP inside a byte has ended it; T_ADDR, T_RX and T_TX are gone */
#define XI2C_ST_T_DROP      KW_BIT(15)  /* RO, with one of the three: the byte written to TDATA last was not sent */
#define XI2C_ST_T_RSA       KW_BIT(16)  /* RO, with T_ADDR: the address followed a repeated START */
#define XI2C_ST_T_GC        KW_BIT(17)  /* RO, with T_ADDR: general call */
#define XI2C_ST_T_SLOT(st)  (((st) >> 20) & 3u)     /* RO, with T_ADDR: number of the OWN register */
#define XI2C_ST_T_MATCH(st) (((st) >> 24) & 0x7Fu)  /* RO, with T_ADDR: the address on the bus */
#define XI2C_TDATA      0x18u           /* RW, 8 bits, target role: byte received, byte to send */
#define XI2C_TACK       0x1Cu           /* WO: 0 acknowledges the address or the byte received, 1 refuses it. An answer
                                         * that an error has overtaken (T_ERR, and nothing waits) is ignored, in TDATA, too:
                                         * no driver can close the time between its look at STATUS and its write */
#define XI2C_OWN(n)     (0x20u + 4u * (n))  /* RW, n = 0 to 3: own address in bits 6:0, address bits not compared in 14:8 */
#define XI2C_OWN_ON         KW_BIT(15)
#define XI2C_OWN_GC         KW_BIT(16)  /* answer to a write to address 0, too */
#define XI2C_OWNS       4u

/* The data of a device. */
struct xi2c_data {
    struct kw_i2c_bus bus;              /* first: the class part */
    struct kw_drv_wait wait;
    /* What follows, CTRL and CMD are shared with the handler: bus.irq_lock. */
    const struct kw_i2c_msg *msg;       /* the message that is running */
    uint32_t ctrl;                      /* what CTRL holds */
    uint16_t pos;                       /* bytes of msg that are done */
    uint8_t  state;                     /* ST_* in xi2c.c: what the command in flight does */
    int8_t   result;                    /* of the command chain, valid after the wait */
#if KW_CFG_I2C_TARGET
    uint8_t  held;                      /* HELD_* in xi2c.c: what waits for an answer while the clock is held */
    uint8_t  own;                       /* bit n: OWN(n) is on */
#endif
    uint8_t  need_stop;                 /* a STOP is owed: SCL was held. Bus lock */
    uint8_t  on;                        /* the registers have a clock. Changed with both locks held; either one is enough to
                                         * read it */
};

#endif /* DRV_XI2C_H */
