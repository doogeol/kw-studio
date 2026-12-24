/* Registers of the Synopsys DesignWare Mobile Storage Host Controller ("DW MSHC"): what the driver uses of them. All are 32
 * bits wide. The names are those of the databook, shortened. */
#ifndef DRV_DW_MSHC_REGS_H
#define DRV_DW_MSHC_REGS_H

#include <kw/reg.h>

/* The registers marked "locked" take no write while CMD bit 31 is set: the write is dropped and HLE is raised. */
#define DW_CTRL                 0x00u
#define DW_PWREN                0x04u
#define DW_CLKDIV               0x08u       /* locked */
#define DW_CLKSRC               0x0Cu       /* locked */
#define DW_CLKENA               0x10u       /* locked */
#define DW_TMOUT                0x14u       /* locked */
#define DW_CTYPE                0x18u       /* locked */
#define DW_BLKSIZ               0x1Cu       /* locked */
#define DW_BYTCNT               0x20u       /* locked */
#define DW_INTMASK              0x24u
#define DW_CMDARG               0x28u       /* locked */
#define DW_CMD                  0x2Cu       /* locked */
#define DW_RESP(n)              (0x30u + 4u * (n))
#define DW_MINTSTS              0x40u       /* RINTSTS & INTMASK */
#define DW_RINTSTS              0x44u       /* write 1 to clear */
#define DW_STATUS               0x48u
#define DW_FIFOTH               0x4Cu
#define DW_VERID                0x6Cu
#define DW_HCON                 0x70u
#define DW_RST_N                0x78u
#define DW_BMOD                 0x80u
#define DW_PLDMND               0x84u
#define DW_DBADDR               0x88u
#define DW_IDSTS                0x8Cu       /* write 1 to clear */
#define DW_IDINTEN              0x90u

/* CTRL */
#define DW_CTRL_RESET           KW_BIT(0)   /* bits 0 to 2 clear themselves when the reset is over */
#define DW_CTRL_FIFO_RESET      KW_BIT(1)
#define DW_CTRL_DMA_RESET       KW_BIT(2)
#define DW_CTRL_RESETS          (DW_CTRL_RESET | DW_CTRL_FIFO_RESET | DW_CTRL_DMA_RESET)
#define DW_CTRL_INT_EN          KW_BIT(4)
#define DW_CTRL_IDMAC           KW_BIT(25)  /* the internal DMA moves the data: the FIFO window is closed */

/* CTYPE */
#define DW_CTYPE_1BIT           0x00000000u
#define DW_CTYPE_4BIT           0x00000001u
#define DW_CTYPE_8BIT           0x00010000u

/* CMD */
#define DW_CMD_START            KW_BIT(31)  /* reads 1 until the command is taken */
#define DW_CMD_HOLD             KW_BIT(29)
#define DW_CMD_UPD_CLK          KW_BIT(21)
#define DW_CMD_INIT             KW_BIT(15)
#define DW_CMD_STOP_ABORT       KW_BIT(14)
#define DW_CMD_WAIT_PRV         KW_BIT(13)
#define DW_CMD_WRITE            KW_BIT(10)
#define DW_CMD_DATA             KW_BIT(9)
#define DW_CMD_CRC              KW_BIT(8)
#define DW_CMD_LONG             KW_BIT(7)
#define DW_CMD_RESP             KW_BIT(6)
/* Takes over CLKDIV, CLKSRC and CLKENA, and sends nothing. Never followed by Command Done. */
#define DW_CLOCK_CMD            (DW_CMD_START | DW_CMD_UPD_CLK | DW_CMD_WAIT_PRV)

/* INTMASK, MINTSTS, RINTSTS */
#define DW_INT_RE               KW_BIT(1)   /* response: start bit, index or end bit wrong */
#define DW_INT_CD               KW_BIT(2)   /* command done */
#define DW_INT_DTO              KW_BIT(3)   /* data transfer over; words may still be in the FIFO */
#define DW_INT_TXDR             KW_BIT(4)   /* level: FIFO at or below TX_WMark during a write */
#define DW_INT_RXDR             KW_BIT(5)   /* level: FIFO above RX_WMark during a read */
#define DW_INT_RCRC             KW_BIT(6)
#define DW_INT_DCRC             KW_BIT(7)
#define DW_INT_RTO              KW_BIT(8)
#define DW_INT_DRTO             KW_BIT(9)
#define DW_INT_HTO              KW_BIT(10)  /* the FIFO stopped the card clock for the time of TMOUT; nothing is lost */
#define DW_INT_FRUN             KW_BIT(11)
#define DW_INT_HLE              KW_BIT(12)  /* a write to a locked register or a command was dropped */
#define DW_INT_SBE              KW_BIT(13)
#define DW_INT_EBE              KW_BIT(15)  /* read: end bit; write: no CRC status from the device */
#define DW_INT_ALL              0xFFFFFFFFu
#define DW_INT_CMD_ERR          (DW_INT_RE | DW_INT_RCRC | DW_INT_RTO | DW_INT_HLE)
#define DW_INT_DATA_ERR         (DW_INT_DCRC | DW_INT_DRTO | DW_INT_FRUN | DW_INT_SBE | DW_INT_EBE)
/* INTMASK while the handler moves words: everything but the end of an auto-stop, which is not used. */
#define DW_INT_PIO              (DW_INT_DMA | DW_INT_RXDR | DW_INT_TXDR)
/* INTMASK in the command phase, with the internal DMA, and behind the last word. */
#define DW_INT_DMA              (DW_INT_CMD_ERR | DW_INT_DATA_ERR | DW_INT_CD | DW_INT_DTO | DW_INT_HTO)

/* STATUS */
#define DW_STATUS_CMD_FSM       KW_MASK(7, 4)       /* 0: no command is under way */
#define DW_STATUS_BUSY          KW_BIT(9)           /* DAT0 is low */
#define DW_STATUS_FSM_BUSY      KW_BIT(10)          /* the data path is at work */
#define DW_STATUS_FIFO_COUNT    KW_MASK(29, 17)     /* words */

/* FIFOTH */
#define DW_FIFOTH_TX_WMARK      KW_MASK(11, 0)
#define DW_FIFOTH_RX_WMARK      KW_MASK(27, 16)
#define DW_FIFOTH_MSIZE         KW_MASK(30, 28)     /* burst of the internal DMA: 0 = 1 word, 2 = 8 words */

/* VERID, bits 15:0: from this release on the FIFO window is at 0x200, before it at 0x100. */
#define DW_VERID_240A           0x240Au
#define DW_DATA_OLD             0x100u
#define DW_DATA_240A            0x200u

/* HCON */
#define DW_HCON_ADDR64          KW_BIT(27)          /* the internal DMA has other registers and descriptors */
#define DW_HCON_DATA_WIDTH      KW_MASK(9, 7)       /* 1 = 32 bits */

/* BMOD */
#define DW_BMOD_SWR             KW_BIT(0)
#define DW_BMOD_FB              KW_BIT(1)
#define DW_BMOD_DE              KW_BIT(7)

/* IDSTS */
#define DW_IDSTS_FBE            KW_BIT(2)           /* bus error */
#define DW_IDSTS_DU             KW_BIT(4)           /* a descriptor without OWN */
#define DW_IDSTS_CES            KW_BIT(5)
#define DW_IDSTS_ALL            0x337u

/* Descriptor of the internal DMA, 32-bit form: four words, DES1 = bytes, DES2 = buffer, DES3 = next descriptor. DES0: */
#define DW_DES0_OWN             KW_BIT(31)
#define DW_DES0_CH              KW_BIT(4)           /* DES3 is the address of the next one */
#define DW_DES0_FS              KW_BIT(3)
#define DW_DES0_LD              KW_BIT(2)
#define DW_DES0_DIC             KW_BIT(1)

_Static_assert(DW_CLOCK_CMD == 0x80202000u && DW_INT_CMD_ERR == 0x1142u && DW_INT_DATA_ERR == 0xAA80u &&
               DW_INT_PIO == 0xBFFEu && DW_INT_DMA == 0xBFCEu, "a bit of the DW MSHC is wrong");

#endif /* DRV_DW_MSHC_REGS_H */
