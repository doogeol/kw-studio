/* The clock of the DMA controller under test. */
#ifndef DMACLK_H
#define DMACLK_H

extern int dmaclk_enables;      /* enables without their disable; a test may set it */
extern int dmaclk_refuse;       /* 1: the next enable fails with KW_ETIMEOUT */

#endif /* DMACLK_H */
