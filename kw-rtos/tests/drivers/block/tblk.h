/* A block device without a memory: it counts its calls and answers what the test has written into its data. */
#ifndef TBLK_H
#define TBLK_H

#include <stdint.h>

#define TBLK_BLOCKS 8u                          /* blocks of 512 bytes; block n reads as n in every byte */

struct tblk_data {
    int probe_result, sync_result;              /* what probe() and sync() answer */
    uint32_t reads, writes, syncs;
    uint32_t block, count;                      /* of the last read or write */
};

#endif /* TBLK_H */
