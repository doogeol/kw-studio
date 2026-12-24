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
#define XI2C_CTRL_IE        KW_BIT(1)   /* interrupt while EN and one of DONE ARB T_ADDR T_RX T_TX T_STOP is set */
#define XI2C_CTRL_TGT_EN    KW_BIT(2)   /* answer to OWNADDR */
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
#define XI2C_ST_T_ADDR      KW_BIT(8)   /* W1C: own address seen. While T_ADDR, T_RX or T_TX is set SCL is held low */
#define XI2C_ST_T_READ      KW_BIT(9)   /* RO: direction of that exchange, 1 = the other controller reads */
#define XI2C_ST_T_RX        KW_BIT(10)  /* RO: a byte waits in TDATA; cleared by writing TACK */
#define XI2C_ST_T_TX        KW_BIT(11)  /* RO: the next byte is needed; cleared by writing TDATA */
#define XI2C_ST_T_STOP      KW_BIT(12)  /* W1C: STOP or repeated START has ended the exchange */
#define XI2C_OWNADDR    0x14u           /* RW, 7 bits */
#define XI2C_TDATA      0x18u           /* RW, 8 bits, target role: byte received, byte to send */
#define XI2C_TACK       0x1Cu           /* WO: 0 acknowledges the byte received, 1 refuses it */

/* The data of a device. */
struct xi2c_data {
    struct kw_i2c_bus bus;              /* first: the class part */
    struct kw_drv_wait wait;
    kw_drv_spin_t irq_lock;             /* everything below, CTRL and CMD: shared with the handler */
    const struct kw_i2c_msg *msg;       /* the message that is running */
    uint32_t ctrl;                      /* what CTRL holds */
    uint16_t pos;                       /* bytes of msg that are done */
    uint8_t  state;                     /* ST_* in xi2c.c: what the command in flight does */
    int8_t   result;                    /* of the command chain, valid after the wait */
    uint8_t  tnack;                     /* target role: refuse the bytes of this exchange */
    uint8_t  need_stop;                 /* a STOP is owed: SCL was held. Bus lock */
    uint8_t  on;                        /* clock on, IP enabled. Bus lock */
};

#endif /* DRV_XI2C_H */
