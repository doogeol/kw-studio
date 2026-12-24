/* SPI NOR flash: numbers for the devicetree, and for C code that reads kw_flash_info.part.
 *
 *     #include <kw/dt-bindings/spi_nor.h>
 *     nor0: flash@0 { compatible = "jedec,spi-nor"; kw,part = <KW_NOR_GD25Q64H>; ... };
 *
 * Nothing but #define lines: the devicetree compiler step reads this file, too. A number, once given, keeps its meaning. */
#ifndef KW_DT_BINDINGS_SPI_NOR_H
#define KW_DT_BINDINGS_SPI_NOR_H

/* kw,part: the exact part. Needed where the ID does not tell (marked "shared"): without it the driver takes what all parts
 * with that ID have in common and refuses permanent locks. 0: not named. 0xC0 to 0xFF: parts of the board, defined in
 * boards/<board>/nor_parts.c. */
#define KW_NOR_UNKNOWN          0
/* Winbond */
#define KW_NOR_W25Q32JV         1       /* 4 MiB, ID EF 40 16 */
#define KW_NOR_W25Q32JV_M       2       /* EF 70 16 */
#define KW_NOR_W25Q64JV         3       /* 8 MiB, EF 40 17 */
#define KW_NOR_W25Q64JV_M       4       /* EF 70 17 */
#define KW_NOR_W25Q128JV        5       /* 16 MiB, EF 40 18 */
#define KW_NOR_W25Q128JV_M      6       /* EF 70 18 */
#define KW_NOR_W25Q64JW_M       7       /* 1.8 V, EF 80 17 */
/* GigaDevice */
#define KW_NOR_GD25Q32E         17      /* 4 MiB, C8 40 16; GD25B32E, too */
#define KW_NOR_GD25Q64E         18      /* 8 MiB, C8 40 17, shared */
#define KW_NOR_GD25Q64H         19      /* the same ID */
#define KW_NOR_GD25Q128E        20      /* 16 MiB, C8 40 18 */
#define KW_NOR_GD25LQ128E       21      /* 1.8 V, C8 60 18 */
#define KW_NOR_GD25Q16E         22      /* 2 MiB, C8 40 15 */
/* Puya */
#define KW_NOR_P25Q16H          33      /* 2 MiB, 85 60 15; P25Q16LE, too */
#define KW_NOR_P25Q80H          34      /* 1 MiB, 85 60 14 */
#define KW_NOR_P25Q32H          35      /* 4 MiB, 85 60 16, shared */
#define KW_NOR_P25Q32SH         36      /* the same ID */
#define KW_NOR_P25Q32H_D        41      /* the same ID: P25Q32H with ordering option "D". Such a board MUST name it */
#define KW_NOR_P25Q128H         37      /* 16 MiB, 85 60 18 */
#define KW_NOR_PY25Q32HB        38      /* 4 MiB, 85 20 16 */
#define KW_NOR_PY25Q64HA        39      /* 8 MiB, 85 20 17 */
#define KW_NOR_PY25Q128HA       40      /* 16 MiB, 85 20 18 */
/* Macronix */
#define KW_NOR_MX25L3233F       49      /* 4 MiB, C2 20 16 */
#define KW_NOR_MX25L6433F       50      /* 8 MiB, C2 20 17 */
#define KW_NOR_MX25L12835F      51      /* 16 MiB, C2 20 18, shared */
#define KW_NOR_MX25L12833F      52      /* the same ID */
#define KW_NOR_MX25U6432F       53      /* 1.8 V, C2 25 37 */
#define KW_NOR_MX25U12832F      54      /* 1.8 V, C2 25 38 */
#define KW_NOR_MX25R6435F       55      /* 8 MiB, low power, C2 28 17 */

/* kw,user-access: what isolated programs may do with the chip; a sum. 0 (the default): only ask what it is. */
#define KW_NOR_USER_READ        1       /* read the array, inside kw,user-range, and the unique ID */
#define KW_NOR_USER_WRITE       2       /* program and erase, inside kw,user-range */
#define KW_NOR_USER_PROT        4       /* protection and status registers, of the whole chip */
#define KW_NOR_USER_SEC_READ    8       /* read the security registers */
#define KW_NOR_USER_SEC_WRITE   16      /* program and erase them */
#define KW_NOR_USER_CMD         32      /* the commands listed in kw,user-opcodes */

#endif /* KW_DT_BINDINGS_SPI_NOR_H */
