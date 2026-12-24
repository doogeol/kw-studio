/* kw-bl1, DWC_mshc command words: ((index << 8 | flags) << 16) | transfer mode.
 * flags: 1 long answer, 2 short answer, 3 short answer with busy, 0x08 check CRC, 0x10 check index, 0x20 data;
 * mode: 0x10 = from the device, 0x22 = block count valid, several blocks. */
#define HC(idx, fl, mode) ((((uint32_t)(idx) << 8 | (fl)) << 16) | (mode))
#define HC_CMD0_INIT HC(0, 0x00, 0)
#define HC_CMD0      HC(0, 0x00, 0)
#define HC_CMD1      HC(1, 0x02, 0)
#define HC_CMD2      HC(2, 0x09, 0)
#define HC_CMD3      HC(3, 0x1A, 0)
#define HC_CMD6      HC(6, 0x1B, 0)
#define HC_CMD7      HC(7, 0x1A, 0)
#define HC_CMD13     HC(13, 0x1A, 0)
#define HC_CMD17     HC(17, 0x3A, 0x10)
#define HC_CMD23     HC(23, 0x1A, 0)
#define HC_CMD24     HC(24, 0x3A, 0x00)
#define HC_CMD25     HC(25, 0x3A, 0x22)         /* multi-block with block count: one block after CMD23 */
