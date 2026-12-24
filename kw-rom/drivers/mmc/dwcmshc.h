/* kw-rom: command words of the DWC_mshc host = its register 0x0C: ((index << 8 | flags) << 16) | transfer mode.
 * Flags: 1:0 answer (1 long, 2 short, 3 short with busy), 0x08 check CRC, 0x10 check index, 0x20 data. Transfer mode
 * 0x10 = read. scripts/check_insn.py refuses any command that is not in contract 3.1. */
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
