/* Host tests: builds image files (= slot contents, contract 2.1) from a description, good ones and broken ones. */
#ifndef MKIMG_H
#define MKIMG_H
#include <stdint.h>

#define IMG_FILE_MAX (4096u + 454656u + 4096u)

struct img {                            /* names and meaning of contract 2.2; img_init() gives a good image */
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t size, load, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp;
    uint32_t ids[8];                    /* chip id | board id << 16 */
    uint8_t  reserved;                  /* value of every reserved byte */
    int      confirmed;                 /* state word 0 as contract 2.5 says */
    uint32_t state_xor;                 /* spoils that word */
    uint32_t claim;                     /* payload_size in the header when it is not the truth; 0 = `size` */
    int      bad_payload;               /* one bit of the stored payload is wrong */
    uint32_t hdr_crc_xor;               /* spoils the header CRC */
};

/* A small good image for a slot: 1..2 BL1, 3..4 firmware, 0 (stream) firmware. Every slot loads to a place of its own,
 * so RAM shows which images were loaded. */
void     img_init(struct img *i, uint32_t slot, uint32_t version);
uint32_t img_len(const struct img *i);                  /* bytes of the file, padding included */
uint32_t img_build(uint8_t *file, const struct img *i); /* writes the file, returns its header CRC */
uint32_t img_put(uint32_t medium, uint32_t slot, const struct img *i);  /* the same into a slot */
/* Shorthand: a good image of that version in a slot. */
void     put(uint32_t medium, uint32_t slot, uint32_t version, int confirmed);

/* CRC-32 (IEEE 802.3) in the plain bitwise form, to compare the ROM's with: contract 1. */
uint32_t t_crc32(const void *p, uint32_t len);
uint32_t get32(const uint8_t *p);
void     put32(uint8_t *p, uint32_t v);
#endif
