/* The sample's little-endian wire format. Replace this file with product definitions. */
#ifndef KW_PRODUCT_H
#define KW_PRODUCT_H
#include <stdint.h>

#define PRODUCT_MAGIC 0x31445250u    /* PRD1, little endian */
#define PRODUCT_ID    0x42u
#define PRODUCT_OK    1u
struct product_header {
    uint32_t magic;
    uint16_t product, chip;
    uint32_t version, payload_block, size, load, vectors, checksum, flags, header_crc;
};
#endif
