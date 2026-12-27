/* SPI NOR flash: the parts that the driver knows, and the arithmetic of protected ranges (spi_nor_parts.h).
 * 드라이버가 아는 SPI NOR 플래시 부품과 보호 범위 계산(spi_nor_parts.h) */
#include <stddef.h>
#include <string.h>
#include "flash/spi_nor_parts.h"

/* What the families stand for: WB Winbond JV and JW; GDE, GDH, GDL, GD16 GigaDevice E, H, LQ and the 2 MiB chip; P16 the
 * small Puya P25Q, P32 P25Q32H and 128H, P32S with a failure bit, P32D ordering option "D" (31h invalid, 01h with two
 * bytes; its configuration register is read by 45h, so no individual locks), PY PY25Q; MXF and MX35 Macronix with 68h and
 * an OTP area of 2 x 512 and 1 x 512 bytes, MX32 and MX64 the same two without 68h, MXR MX25R.
 * 제품군별 의미. WB는 Winbond JV와 JW다. GDE, GDH, GDL, GD16은 각각 GigaDevice E, H, LQ, 2 MiB 칩이다. P16은 소형 Puya P25Q,
 * P32는 P25Q32H와 128H, P32S는 실패 비트가 있는 제품, P32D는 주문 옵션 "D"다(31h 무효, 01h에 2바이트 사용, 설정 레지스터를
 * 45h로 읽으므로 개별 잠금 없음). PY는 PY25Q다. MXF와 MX35는 68h가 있고 OTP 영역이 각각 2 x 512바이트와 1 x 512바이트인
 * Macronix 칩이다. MX32와 MX64는 각각 같은 구성에서 68h가 빠진 제품이고 MXR은 MX25R이다. */
enum { F_WB, F_GDE, F_GDH, F_GDL, F_GD16, F_P16, F_P32, F_P32S, F_P32D, F_PY, F_MXF, F_MX35, F_MX32, F_MX64, F_MXR };

#define A_VOL   (NOR_P_A | NOR_P_VOL)
#define B_FAIL  (NOR_P_B | NOR_P_FAILB)
#define L_BOTH  (NOR_L_SRP | NOR_L_PERM)
#define REGS(n, lg) NOR_SEC(NOR_SEC_REGS, n, lg)
#define OTP(n)      NOR_SEC(NOR_SEC_OTP, n, 9)
#define P_FAST  (2u | NOR_M_PAGE | NOR_M_FASTCE)

/*               sr                                    prot                 units      seal       sec          sec2  misc
 *               guard                 t_w t_pp t_4k t_64k mhz mhz4
 * 필드 순서 sr prot units seal sec sec2 misc guard t_w t_pp t_4k t_64k mhz mhz4 */
static const struct spi_nor_family families[] = {
    [F_WB]   = { NOR_QE_31H | NOR_R3_11H,              A_VOL,               NOR_U_WPS, NOR_L_SRL, REGS(3, 8),  0x31, 1u,
                 { 0x83, 0xBF, 0x1F }, 15, 3, 40, 20, 104, 104 },
    [F_GDE]  = { NOR_QE_31H | NOR_R3_11H | NOR_DC_SR3, A_VOL,               0,         L_BOTH,    REGS(3, 10), 0x31, 2u,
                 { 0x83, 0xBF, 0x1F }, 30, 4, 80, 30, 104, 104 },
    [F_GDH]  = { NOR_QE_31H | NOR_R3_11H | NOR_DC_SR3, A_VOL,               0,         NOR_L_SRL, REGS(3, 10), 0x31, 2u,
                 { 0x83, 0xBF, 0x1F }, 30, 3, 50, 20, 104, 104 },
    [F_GDL]  = { NOR_QE_01W,                           A_VOL,               0,         L_BOTH,    REGS(3, 10), 0x31, 2u,
                 { 0x83, 0xBF, 0xFF }, 50, 4, 50, 30, 104, 104 },
    [F_GD16] = { NOR_QE_01W | NOR_DC_SR2,              A_VOL,               0,         L_BOTH,    REGS(2, 10), 0x20, 2u,
                 { 0x83, 0xBF, 0xFF }, 30, 4, 80, 30, 104, 104 },
    [F_P16]  = { NOR_QE_01W | NOR_R3_31H,              A_VOL,               0,         L_BOTH,    REGS(3, 9),  0x31, P_FAST | NOR_M_DP,
                 { 0x83, 0xBF, 0xFF }, 12, 3, 2, 1, 104, 104 },
    [F_P32]  = { NOR_QE_31H | NOR_R3_11H,              A_VOL,               NOR_U_WPS, L_BOTH,    REGS(3, 10), 0x31, P_FAST,
                 { 0x83, 0xBF, 0x1F }, 12, 3, 3, 1, 104, 104 },
    [F_P32S] = { NOR_QE_31H | NOR_R3_11H,              A_VOL | NOR_P_FAIL2, NOR_U_WPS, L_BOTH,    REGS(3, 10), 0x31, P_FAST,
                 { 0x83, 0xBF, 0x1F }, 12, 3, 3, 1, 104, 104 },
    [F_P32D] = { NOR_QE_01W,                           A_VOL,               0,         L_BOTH,    REGS(3, 10), 0x31, P_FAST,
                 { 0x83, 0xBF, 0xFF }, 12, 3, 3, 1, 104, 104 },
    [F_PY]   = { NOR_QE_31H | NOR_R3_11H,              A_VOL | NOR_P_FAIL2, NOR_U_WPS, L_BOTH,    REGS(3, 10), 0x31, 2u,
                 { 0x83, 0xBF, 0x1F }, 12, 3, 30, 12, 104, 104 },
    [F_MXF]  = { NOR_QE_S1B6,                          B_FAIL,              NOR_U_DPB, 0,         OTP(2),      0,    NOR_M_PP38,
                 { 0xC3, 0xF8, 0xFF }, 40, 3, 20, 20, 104, 84 },
    [F_MX35] = { NOR_QE_S1B6,                          B_FAIL,              NOR_U_DPB, 0,         OTP(1),      0,    NOR_M_PP38,
                 { 0xC3, 0xF8, 0xFF }, 40, 2, 12, 7, 104, 84 },
    [F_MX32] = { NOR_QE_S1B6,                          B_FAIL,              0,         0,         OTP(1),      0,    NOR_M_PP38,
                 { 0xC3, 0xFE, 0xFF }, 40, 2, 20, 10, 133, 80 },
    [F_MX64] = { NOR_QE_S1B6,                          B_FAIL,              0,         0,         OTP(2),      0,    NOR_M_PP38,
                 { 0xC3, 0xFE, 0xFF }, 40, 2, 20, 10, 133, 80 },
    [F_MXR]  = { NOR_QE_S1B6 | NOR_R3_CR2,             B_FAIL,              0,         0,         OTP(2),      0,    NOR_M_PP38,
                 { 0xC3, 0xFF, 0xFD }, 30, 10, 24, 35, 33, 8 },
};

#define SHARED  NOR_PF_SHARED_ID
#define SUBSET  (NOR_PF_SHARED_ID | NOR_PF_SUBSET)
static const struct spi_nor_part parts[] = {
    { { 0xEF, 0x40, 0x16 }, KW_NOR_W25Q32JV,    F_WB,   0 },
    { { 0xEF, 0x70, 0x16 }, KW_NOR_W25Q32JV_M,  F_WB,   0 },
    { { 0xEF, 0x40, 0x17 }, KW_NOR_W25Q64JV,    F_WB,   0 },
    { { 0xEF, 0x70, 0x17 }, KW_NOR_W25Q64JV_M,  F_WB,   0 },
    { { 0xEF, 0x40, 0x18 }, KW_NOR_W25Q128JV,   F_WB,   0 },
    { { 0xEF, 0x70, 0x18 }, KW_NOR_W25Q128JV_M, F_WB,   0 },
    { { 0xEF, 0x80, 0x17 }, KW_NOR_W25Q64JW_M,  F_WB,   0 },
    { { 0xC8, 0x40, 0x16 }, KW_NOR_GD25Q32E,    F_GDE,  0 },
    { { 0xC8, 0x40, 0x17 }, KW_NOR_GD25Q64E,    F_GDE,  SUBSET },
    { { 0xC8, 0x40, 0x17 }, KW_NOR_GD25Q64H,    F_GDH,  SHARED },
    { { 0xC8, 0x40, 0x18 }, KW_NOR_GD25Q128E,   F_GDE,  0 },
    { { 0xC8, 0x60, 0x18 }, KW_NOR_GD25LQ128E,  F_GDL,  0 },
    { { 0xC8, 0x40, 0x15 }, KW_NOR_GD25Q16E,    F_GD16, 0 },
    { { 0x85, 0x60, 0x15 }, KW_NOR_P25Q16H,     F_P16,  0 },
    { { 0x85, 0x60, 0x14 }, KW_NOR_P25Q80H,     F_P16,  0 },
    { { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32H,     F_P32,  SUBSET },
    { { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32SH,    F_P32S, SHARED },
    { { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32H_D,   F_P32D, SHARED },
    { { 0x85, 0x60, 0x18 }, KW_NOR_P25Q128H,    F_P32,  0 },
    { { 0x85, 0x20, 0x16 }, KW_NOR_PY25Q32HB,   F_PY,   0 },
    { { 0x85, 0x20, 0x17 }, KW_NOR_PY25Q64HA,   F_PY,   0 },
    { { 0x85, 0x20, 0x18 }, KW_NOR_PY25Q128HA,  F_PY,   0 },
    { { 0xC2, 0x20, 0x16 }, KW_NOR_MX25L3233F,  F_MX32, 0 },
    { { 0xC2, 0x20, 0x17 }, KW_NOR_MX25L6433F,  F_MX64, 0 },
    { { 0xC2, 0x20, 0x18 }, KW_NOR_MX25L12835F, F_MX35, SUBSET },
    { { 0xC2, 0x20, 0x18 }, KW_NOR_MX25L12833F, F_MXF,  SHARED },
    { { 0xC2, 0x25, 0x37 }, KW_NOR_MX25U6432F,  F_MXF,  0 },
    { { 0xC2, 0x25, 0x38 }, KW_NOR_MX25U12832F, F_MXF,  0 },
    { { 0xC2, 0x28, 0x17 }, KW_NOR_MX25R6435F,  F_MXR,  0 },
};

/* A board that defines nor_parts.c replaces them.
 * 보드에 nor_parts.c가 있으면 그 정의로 대체한다. */
__attribute__((weak)) const struct spi_nor_part kw_board_nor_parts[1] = { { { 0, 0, 0 }, 0, 0, 0 } };
__attribute__((weak)) const uint32_t kw_board_nor_nparts = 0u;
__attribute__((weak)) const struct spi_nor_family kw_board_nor_families[1] = { { .sr = 0 } };

/* ---- look-up --------------------------------------------------------------------------------------
 * 항목 조회 */
static const struct spi_nor_part *find_in(const struct spi_nor_part *p, uint32_t n, const uint8_t id[3], uint32_t part)
{
    for (; n != 0u; n--, p++)
        if (part != 0u ? p->part == part
                       : memcmp(p->id, id, sizeof p->id) == 0 && (p->flags & SUBSET) != NOR_PF_SHARED_ID)
            return p;
    return NULL;
}

const struct spi_nor_part *spi_nor_find_part(const uint8_t id[3], uint32_t part)
{
    const struct spi_nor_part *p = find_in(kw_board_nor_parts, kw_board_nor_nparts, id, part);

    return p != NULL ? p : find_in(parts, sizeof parts / sizeof parts[0], id, part);
}

const struct spi_nor_family *spi_nor_family_of(const struct spi_nor_part *p)
{
    return (p->family & NOR_FAMILY_BOARD) != 0u ? &kw_board_nor_families[p->family & ~NOR_FAMILY_BOARD] : &families[p->family];
}

/* ---- protected ranges -----------------------------------------------------------------------------
 * 보호 범위 */
void spi_nor_bp_range(uint32_t size, uint32_t rule_b, uint32_t code, uint32_t r[2])
{
    uint32_t n = code & 15u, len, lo, hi;

    if (n == 0u) {
        len = 0u;
    } else if (rule_b != 0u) {
        len = 0x10000u << (n - 1u);
    } else if (n >= 7u) {
        len = size;
    } else if ((code & NOR_C_4K) != 0u) {
        len = 0x1000u << (n - 1u);
        if (len > 0x8000u)
            len = n == 6u && size <= 0x200000u ? size : 0x8000u;    /* n = 6 is "all" on chips of 2 MiB and less
                 * 2 MiB 이하 칩에서 n = 6은 전체를 뜻한다. */
    } else {
        len = size >> 6;
        if (len < 0x10000u)
            len = 0x10000u;
        len <<= n - 1u;
    }
    if (len > size)
        len = size;
    if ((code & NOR_C_BOTTOM) != 0u) {
        lo = 0u;
        hi = len;
    } else {
        lo = size - len;
        hi = size;
    }
    if ((code & NOR_C_CMP) != 0u) {
        if (lo == 0u) {
            lo = hi;
            hi = size;
        } else {
            hi = lo;
            lo = 0u;
        }
    }
    if (lo == hi)
        lo = hi = 0u;
    r[0] = lo;
    r[1] = hi;
}

int spi_nor_bp_find(uint32_t size, uint32_t rule_b, uint32_t bottom, const uint32_t want[2], uint32_t got[2])
{
    uint32_t code, best = 0xFFFFFFFFu, r[2];

    for (code = 0u; code < 0x80u; code++) {
        if (rule_b != 0u ? (code & 0x70u) != bottom : (code & 8u) != 0u)
            continue;
        if (rule_b == 0u && (code & (NOR_C_4K | 15u)) == (NOR_C_4K | 6u))
            continue;                               /* W25Q does not list it, and PY25Q32HB contradicts itself there
                                                     * W25Q에는 해당 항목이 없고 PY25Q32HB에서는 설명이 서로 맞지 않는다. */
        spi_nor_bp_range(size, rule_b, code, r);
        if (r[0] == want[0] && r[1] == want[1]) {
            got[0] = r[0];
            got[1] = r[1];
            return (int)code;
        }
        if (r[0] <= want[0] && r[1] >= want[1] && r[1] - r[0] < best) {
            best = r[1] - r[0];
            got[0] = r[0];
            got[1] = r[1];
        }
    }
    return -1;
}
