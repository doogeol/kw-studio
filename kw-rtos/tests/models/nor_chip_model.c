/* Behavioural model of SPI NOR flash chips (nor_chip_model.h).
 * SPI NOR 플래시 칩의 동작 모델이다(nor_chip_model.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/dt-bindings/spi_nor.h>
#include "nor_chip_model.h"

/* ---- parts -----------------------------------------------------------------------------------------
 * 부품 */
#define WINBOND .maker = 'W', .w31 = 1, .w11 = 1, .w01two = 1, .lb0 = 3, .nsec = 3, .sec0 = 1, .secsz = 256, .wps = 1, .vol = 1, \
                .uid = 8, .mhz = 104, .mhz4 = 104, .sfdp = 1
#define GIGA(perm_) .maker = 'G', .w31 = 1, .w11 = 1, .lb0 = 3, .nsec = 3, .sec0 = 1, .secsz = 1024, .perm = perm_, .vol = 1, \
                .uid = 16, .dc = 3, .mhz = 104, .mhz4 = 104, .sfdp = 1
#define PUYA    .maker = 'P', .nsec = 3, .lb0 = 3, .sec0 = 1, .perm = 1, .vol = 1, .uid = 16, .mhz = 104, .mhz4 = 104, .sfdp = 1
#define MXIC    .maker = 'M', .w01two = 1, .sfdp = 1

/* Longest status write (ms), page program (us), 4 KiB and 64 KiB erase (ms).
 * 상태 쓰기(ms), 페이지 프로그램(us), 4 KiB와 64 KiB 지우기(ms)의 최대 시간 */
#define SHEET(w, pp, e4, e64) .max_w = w, .max_pp_us = pp, .max_4k = e4, .max_64k = e64

const struct nor_chip_part nor_chip_parts[] = {
    { "W25Q32JV",    { 0xEF, 0x40, 0x16 }, KW_NOR_W25Q32JV,    WINBOND },
    { "W25Q64JV-IM", { 0xEF, 0x70, 0x17 }, KW_NOR_W25Q64JV_M,  WINBOND },
    { "W25Q128JV",   { 0xEF, 0x40, 0x18 }, KW_NOR_W25Q128JV,   WINBOND, SHEET(15, 3000, 400, 2000) },
    { "GD25Q32E",    { 0xC8, 0x40, 0x16 }, KW_NOR_GD25Q32E,    GIGA(1) },
    { "GD25Q64E",    { 0xC8, 0x40, 0x17 }, KW_NOR_GD25Q64E,    .shared = 1, GIGA(1) },
    { "GD25Q64H",    { 0xC8, 0x40, 0x17 }, KW_NOR_GD25Q64H,    .shared = 1, GIGA(0), SHEET(30, 2000, 300, 1000) },
    { "GD25Q128E",   { 0xC8, 0x40, 0x18 }, KW_NOR_GD25Q128E,   GIGA(1), SHEET(30, 2400, 300, 1600) },
    { "GD25LQ128E",  { 0xC8, 0x60, 0x18 }, KW_NOR_GD25LQ128E,  .maker = 'G', .w01two = 1, .w01clear = 0x42, .lb0 = 3, .nsec = 3,
      .sec0 = 1, .secsz = 1024, .perm = 1, .vol = 1, .uid = 16, .mhz = 104, .mhz4 = 104, .sfdp = 1, SHEET(30, 2400, 400, 1200) },
    { "GD25Q16E",    { 0xC8, 0x40, 0x15 }, KW_NOR_GD25Q16E,    .maker = 'G', .w01two = 1, .w01clear = 0x42, .lb0 = 2, .nsec = 2,
      .sec0 = 0, .secsz = 1024, .perm = 1, .vol = 1, .uid = 16, .dc = 2, .mhz = 104, .mhz4 = 104, .sfdp = 1 },
    { "P25Q16H",     { 0x85, 0x60, 0x15 }, KW_NOR_P25Q16H,     PUYA, .cr31 = 1, .w01two = 1, .w01clear = 0x43, .secsz = 512, .page = 1, SHEET(12, 3000, 20, 20) },
    { "P25Q32H",     { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32H,     .shared = 1, PUYA, .w31 = 1, .w11 = 1, .w01clear = 0x43, .secsz = 1024,
      .wps = 1, .page = 1, SHEET(12, 3000, 20, 20) },
    { "P25Q32SH",    { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32SH,    .shared = 1, PUYA, .w31 = 1, .w11 = 1, .w01clear = 0x43, .secsz = 1024,
      .wps = 1, .page = 1, .fail2 = 1, SHEET(12, 2500, 30, 30) },
    { "P25Q32H-D",   { 0x85, 0x60, 0x16 }, KW_NOR_P25Q32H_D,   .shared = 1, PUYA, .w01two = 1, .w01clear = 0x43, .secsz = 1024, .page = 1 },
    { "P25Q128H",    { 0x85, 0x60, 0x18 }, KW_NOR_P25Q128H,    PUYA, .w31 = 1, .w11 = 1, .w01clear = 0x43, .secsz = 1024, .wps = 1,
      .page = 1, SHEET(12, 3000, 30, 30) },
    { "PY25Q32HB",   { 0x85, 0x20, 0x16 }, KW_NOR_PY25Q32HB,   PUYA, .w31 = 1, .w11 = 1, .w01two = 1, .secsz = 1024, .wps = 1, .fail2 = 1, SHEET(12, 2400, 300, 1200) },
    { "PY25Q64HA",   { 0x85, 0x20, 0x17 }, KW_NOR_PY25Q64HA,   PUYA, .w31 = 1, .w11 = 1, .w01two = 1, .secsz = 1024, .wps = 1, .fail2 = 1 },
    { "PY25Q128HA",  { 0x85, 0x20, 0x18 }, KW_NOR_PY25Q128HA,  PUYA, .w31 = 1, .w11 = 1, .w01two = 1, .secsz = 1024, .wps = 1, .fail2 = 1, SHEET(12, 2400, 240, 1200) },
    { "MX25L3233F",  { 0xC2, 0x20, 0x16 }, KW_NOR_MX25L3233F,  MXIC, .otp = 1, .mhz = 133, .mhz4 = 80 },
    { "MX25L6433F",  { 0xC2, 0x20, 0x17 }, KW_NOR_MX25L6433F,  MXIC, .otp = 2, .mhz = 133, .mhz4 = 80 },
    { "MX25L12835F", { 0xC2, 0x20, 0x18 }, KW_NOR_MX25L12835F, .shared = 1, MXIC, .otp = 1, .dpb = 1, .mhz = 104, .mhz4 = 84 },
    { "MX25L12833F", { 0xC2, 0x20, 0x18 }, KW_NOR_MX25L12833F, .shared = 1, MXIC, .otp = 2, .dpb = 1, .mhz = 104, .mhz4 = 84, SHEET(40, 1200, 120, 650) },
    { "MX25U6432F",  { 0xC2, 0x25, 0x37 }, KW_NOR_MX25U6432F,  MXIC, .otp = 2, .dpb = 1, .mhz = 104, .mhz4 = 84, .log2size = 23 },
    { "MX25R6435F",  { 0xC2, 0x28, 0x17 }, KW_NOR_MX25R6435F,  MXIC, .otp = 2, .cr2 = 1, .mhz = 33, .mhz4 = 8, SHEET(30, 10000, 240, 3500) },
    /* Chips that the driver does not know.
     * 드라이버가 모르는 칩 */
    { "old-256K",    { 0xEF, 0x40, 0x12 }, 0, .mhz = 50 },
    { "odd-sfdp",    { 0x1F, 0x86, 0x01 }, 0, .mhz = 50, .sfdp = 1, .log2size = 22 },
    { "odd-mute",    { 0x1F, 0x86, 0x01 }, 0, .mhz = 50, .log2size = 22 },
    { "big-32M",     { 0xEF, 0x40, 0x19 }, 0, .mhz = 50, .log2size = 24 },      /* its array is cut here
         * 여기서 메모리 배열이 잘린다. */
};
const uint32_t nor_chip_nparts = sizeof nor_chip_parts / sizeof nor_chip_parts[0];

uint32_t nor_chip_find(const char *name)
{
    uint32_t i;

    for (i = 0; i < nor_chip_nparts; i++)
        if (strcmp(nor_chip_parts[i].name, name) == 0)
            return i;
    printf("nor_chip_model: no part '%s'\n", name);
    exit(2);
}

/* ---- helpers ----------------------------------------------------------------------------------------
 * 도우미 */
enum { PH_OP, PH_ADDR, PH_DUMMY, PH_OUT, PH_IN, PH_DONE, PH_IGNORE };

static void bad(struct nor_chip *c, const char *what, uint32_t a)
{
    c->violations++;
    c->env->violation(c->env->host, what, c->op, a);
}

static uint32_t rnd(struct nor_chip *c)
{
    c->seed = c->seed * 1103515245u + 12345u;
    return c->seed >> 16;
}

int nor_chip_busy(const struct nor_chip *c)
{
    return c->dead_busy || c->env->now_us(c->env->host) < c->busy_until;
}

static int quad_on(const struct nor_chip *c) { return c->p->maker == 'M' ? (c->vv[0] & 0x40) != 0 : (c->vv[1] & 0x02) != 0; }
static int units_on(const struct nor_chip *c) { return (c->p->wps && (c->vv[2] & 4)) || (c->p->dpb && (c->scur & 0x80)); }

static uint8_t *unit(struct nor_chip *c, uint32_t a)
{
    a %= c->size;
    if (a < 0x10000u)
        return &c->lock[a >> 12];
    if (a >= c->size - 0x10000u)
        return &c->lock[16u + ((a - (c->size - 0x10000u)) >> 12)];
    return &c->lock[32u + (a >> 16)];
}

/* The tables of the data sheets: Winbond, GigaDevice and Puya count sixty-fourths of the chip (at least 64 KiB) or 4 KiB
 * blocks, Macronix 64 KiB blocks.
 * 데이터시트의 표를 따른다. Winbond, GigaDevice, Puya는 칩 용량의 64분의 1(최소 64 KiB) 또는 4 KiB 블록 단위로 센다.
 * Macronix는 64 KiB 블록 단위로 센다. */
static void range_of(const struct nor_chip *c, const uint8_t s[3], uint32_t r[2])
{
    uint32_t bp, len, bottom, all = c->size;

    if (c->p->maker == 'M') {
        bp = s[0] >> 2 & 15u;
        len = bp == 0u ? 0u : bp > 9u ? all : 0x10000u << (bp - 1u);
        bottom = s[1] >> 3 & 1u;
    } else {
        bp = s[0] >> 2 & 7u;
        bottom = s[0] >> 5 & 1u;
        if (bp == 0u)
            len = 0u;
        else if (bp == 7u)
            len = all;
        else if ((s[0] & 0x40u) != 0u)
            len = bp <= 3u ? 0x1000u << (bp - 1u) : bp == 6u && all <= 0x200000u ? all : 0x8000u;
        else
            len = (all / 64u > 0x10000u ? all / 64u : 0x10000u) << (bp - 1u);
    }
    if (len > all)
        len = all;
    r[0] = bottom ? 0u : all - len;
    r[1] = bottom ? len : all;
    if (c->p->maker != 'M' && (s[1] & 0x40u) != 0u) {   /* complement / 보수 */
        if (r[0] == r[1]) {
            r[0] = 0u;
            r[1] = all;
        } else if (r[0] == 0u) {
            r[0] = r[1];
            r[1] = all;
        } else {
            r[1] = r[0];
            r[0] = 0u;
        }
    }
    if (r[0] == r[1])
        r[0] = r[1] = 0u;
}

void nor_chip_range(const struct nor_chip *c, int volatile_too, uint32_t r[2])
{
    range_of(c, volatile_too ? c->vv : c->nv, r);
}

void nor_chip_forbid(struct nor_chip *c, uint32_t lo, uint32_t hi)
{
    c->forbid_lo = lo;
    c->forbid_hi = hi;
}

void nor_chip_allow_sec(struct nor_chip *c, uint32_t registers)
{
    c->sec_judged = 1;
    c->sec_allowed = (uint8_t)registers;
}

/* A command for [a, a + n) of the array: as the driver sent it, before the chip drops the bits that it does not need.
 * 메모리 배열의 [a, a + n) 범위에 보내는 명령이다. 칩이 불필요한 비트를 버리기 전, 드라이버가 보낸 그대로의 값이다. */
static void judge(struct nor_chip *c, uint32_t a, uint32_t n, int write)
{
    if (a >= c->size || n > c->size - a)
        bad(c, "nor: a command behind the end of the chip", a);
    else if (write && c->forbid_lo < c->forbid_hi && a < c->forbid_hi && a + n > c->forbid_lo)
        bad(c, "nor: a write to a forbidden range", a);
}

static void judge_sec(struct nor_chip *c, uint32_t k)
{
    if (c->sec_judged && (c->sec_allowed >> k & 1u) == 0u)
        bad(c, "nor: a command to a forbidden security register", k);
}

int nor_chip_protected(const struct nor_chip *c, uint32_t off, uint32_t len)
{
    uint32_t r[2], a;

    if (c->p->maker == 0)
        return 0;
    if (units_on(c)) {
        for (a = off; a < off + len; a += 0x1000u - (a & 0xFFFu))
            if (*unit((struct nor_chip *)(uintptr_t)c, a))
                return 1;
        return 0;
    }
    range_of(c, c->vv, r);
    return off < r[1] && off + len > r[0];
}

static void work(struct nor_chip *c, uint32_t us, uint32_t addr, uint32_t len)
{
    c->busy_until = c->env->now_us(c->env->host) + us;
    c->busy_op = c->op;
    c->busy_addr = addr;
    c->busy_len = len;
    if (c->cut_work != 0u && --c->cut_work == 0u)
        c->dead = c->cut_busy = 1;
}

/* ---- reset and power --------------------------------------------------------------------------------
 * 리셋과 전원 */
static void to_stored(struct nor_chip *c)
{
    if (c->p->maker == 'G' && !c->p->perm)
        c->nv[1] &= 0xFEu;                      /* GD25Q64H: the power lock ends with the reset pair, too
                                                 * GD25Q64H의 전원 잠금은 리셋 명령 쌍으로도 풀린다. */
    memcpy(c->vv, c->nv, 3);
    if (c->p->maker == 'M') {
        c->vv[1] &= 0x08u;
        c->vv[2] = 0u;
        c->nv[1] &= 0x08u;
        c->nv[2] = 0u;
    }
    memset(c->lock, 1, sizeof c->lock);
    c->wel = c->vol_en = c->otp_mode = c->reset_en = c->continuous = 0;
    c->busy_until = 0;
}

void nor_chip_power_cycle(struct nor_chip *c)
{
    uint32_t i;

    /* Behind a cut the driver looks at a dead bus until its time is over: the clock says nothing about the chip then.
     * 전원이 끊기면 드라이버는 제한 시간이 끝날 때까지 응답 없는 버스를 확인한다. 그때는 클록으로 칩 상태를 알 수 없다. */
    if ((c->dead ? c->cut_busy != 0 : nor_chip_busy(c)) && !c->dead_busy) {
        c->torn_sr += c->busy_op == 0x01 || c->busy_op == 0x31 || c->busy_op == 0x11;
        c->torn_array += c->busy_len != 0u;
        if (c->busy_op == 0x01 || c->busy_op == 0x31 || c->busy_op == 0x11) {
            uint8_t now[3], once = c->p->maker == 'M' ? 0x08 : (uint8_t)(((1u << c->p->nsec) - 1u) << c->p->lb0 | 0x01u);

            memcpy(now, c->nv, 3);
            for (i = 0; i < 3; i++) {
                if (c->tear == 1 || (c->tear == 2 && i == (rnd(c) & 1u)))
                    c->nv[i] = c->before[i];
                else if (c->tear == 3 && now[i] != c->before[i])            /* any mixture of old and new bits
                     * 이전 비트와 새 비트가 임의로 섞인 값 */
                    c->nv[i] = (uint8_t)(now[i] ^ ((now[i] ^ c->before[i]) & rnd(c)));
            }
            if ((c->nv[1] & once & ~c->before[1]) == 0u)
                c->perm_locked = 0;
        } else {
            for (i = 0; i < c->busy_len; i += 1u + (rnd(c) & 7u))
                c->mem[(c->busy_addr + i) % c->size] = (uint8_t)rnd(c);
        }
    }
    if (c->p->maker != 'M' && !c->perm_locked)
        c->nv[1] &= 0xFEu;
    to_stored(c);
    c->fail = 0;
    c->selected = 0;
    c->dead = c->cut_busy = 0;
    c->cut = c->cut_work = 0;
}

void nor_chip_reboot(struct nor_chip *c)
{
    c->dead = c->cut_busy = 0;
    c->cut = c->cut_work = 0;
}

/* ---- status registers -------------------------------------------------------------------------------
 * 상태 레지스터 */
static void sr_write(struct nor_chip *c, uint32_t i, uint8_t v)
{
    uint8_t *t = c->vol_en ? c->vv : c->nv, old = t[i], once = 0, fixed = 0;

    if (i == 0u)
        fixed = 0x03u;
    else if (i == 1u && c->p->maker == 'M')
        once = 0x08u;
    else if (i == 1u) {
        once = (uint8_t)(((1u << c->p->nsec) - 1u) << c->p->lb0);
        fixed = (uint8_t)((c->p->lb0 == 2u ? 0x80u : 0x84u));
    }
    if (c->vol_en && (v & ~c->vv[i] & (once | (i == 1u && c->p->maker != 'M' ? 1u : 0u))) != 0u)
        bad(c, "nor: a lock bit written volatile", v);
    v = (uint8_t)((v & ~fixed) | (old & (once | fixed)));
    if (!c->vol_en) {
        if ((v & ~old & once) != 0u)
            c->one_time_sets++;
        c->sr_writes++;
    }
    t[i] = v;
    c->vv[i] = v;
}

static void after_sr(struct nor_chip *c)
{
    if (!c->vol_en && c->p->perm && (c->nv[1] & 1u) && (c->nv[0] & 0x80u) && !c->perm_locked) {
        c->perm_locked = 1;
        c->one_time_sets++;
    }
}

static void sr_command(struct nor_chip *c)
{
    uint32_t n = c->nin;
    int locked = (c->p->maker != 'M' && (c->vv[1] & 1u)) || ((c->vv[0] & 0x80u) && c->wp_low && !quad_on(c));

    c->writes++;
    if (!c->wel && !c->vol_en) {
        bad(c, "nor: status write without write enable", n);
        return;
    }
    memcpy(c->before, c->nv, 3);
    if (c->op == 0x01) {
        if (n == 0u || n > (c->p->cr2 ? 3u : 2u) || (n == 2u && !c->p->w01two)) {
            bad(c, "nor: 01h with a wrong number of bytes", n);
            return;
        }
        if (!locked) {
            sr_write(c, 0, c->in[0]);
            if (n > 1u)
                sr_write(c, 1, c->in[1]);
            else if (c->p->w01clear)
                sr_write(c, 1, (uint8_t)(c->vv[1] & ~c->p->w01clear));
            if (n > 2u)
                sr_write(c, 2, c->in[2]);
        }
    } else {
        if (n != 1u) {
            bad(c, "nor: 11h or 31h with a wrong number of bytes", n);
            return;
        }
        if (!locked)
            sr_write(c, c->op == 0x11 || c->p->cr31 ? 2 : 1, c->in[0]);
    }
    after_sr(c);
    if (!c->vol_en)
        work(c, c->t_w, 0, 0);
    c->wel = c->vol_en = 0;
}

/* ---- decoding ---------------------------------------------------------------------------------------
 * 디코딩 */
static void form(struct nor_chip *c, uint32_t alen, uint32_t alines, uint32_t dummy, uint32_t dlines, uint32_t out)
{
    c->alen = (uint8_t)alen;
    c->alines = (uint8_t)alines;
    c->dummy = (uint8_t)dummy;
    c->dlines = (uint8_t)dlines;            /* 0: no data / 0이면 데이터가 없다. */
    c->dout = (uint8_t)out;
}

static uint32_t has(const struct nor_chip *c, uint32_t op)
{
    const struct nor_chip_part *p = c->p;
    int mx = p->maker == 'M';

    switch (op) {
    case 0x03: case 0x0B: case 0x02: case 0x20: case 0x05: case 0x06: case 0x9F: case 0x66: case 0x99: case 0xFF: case 0xAB: return 1;
    case 0x5A: return 1;                                /* a chip without SFDP leaves the line high
                                                         * SFDP가 없는 칩은 라인을 High로 둔다. */
    }
    if (p->maker == 0)
        return 0;
    switch (op) {
    case 0x01: case 0x3B: case 0x6B: case 0xEB: case 0x52: case 0xD8: case 0xC7: case 0x15: return 1;
    case 0x35: case 0x32: case 0x48: case 0x42: case 0x44: return !mx;
    case 0x4B: return p->uid;
    case 0x50: return p->vol;
    case 0x11: return p->w11;
    case 0x31: return p->w31 || p->cr31;
    case 0x81: return p->page;
    case 0x36: case 0x39: case 0x3D: return p->wps;
    case 0x7E: case 0x98: return p->wps || p->dpb;
    case 0x38: case 0x2B: case 0xB1: case 0xC1: case 0x2F: return mx;
    case 0x68: case 0xE0: case 0xE1: return p->dpb;
    }
    return 0;
}

static void decode(struct nor_chip *c)
{
    const struct nor_chip_part *p = c->p;
    uint32_t op = c->op, multi = op == 0x3B || op == 0x6B || op == 0xEB || op == 0x32 || op == 0x38;

    c->count[op]++;
    c->phase = PH_IGNORE;
    if (c->env->now_us(c->env->host) < c->deaf_until) {
        bad(c, "nor: command to a chip that has not come back from its reset", 0);
        return;
    }
    if (nor_chip_busy(c) && op != 0x05 && op != 0x35 && op != 0x15 && op != 0x2B && op != 0x66 && op != 0x99) {
        if (op != 0x9F && op != 0xFF && op != 0xAB && op != 0xC1)
            bad(c, "nor: command to a busy chip", 0);
        return;
    }
    if (op == 0x35 && p->maker == 'M') {
        bad(c, "nor: 35h switches this chip to four lines", 0);
        return;
    }
    if (!has(c, op)) {
        bad(c, "nor: the chip has no such command", 0);
        return;
    }
    if (c->hz > (multi ? p->mhz4 : p->mhz) * 1000000u)
        bad(c, "nor: clock too fast for the command", c->hz);
    if ((op == 0x6B || op == 0xEB || op == 0x32 || op == 0x38) && !quad_on(c)) {
        bad(c, "nor: four lines without quad enable", 0);
        return;
    }
    if (c->otp_mode && op != 0x03 && op != 0x0B && op != 0x02 && op != 0x05 && op != 0x06 && op != 0x2B && op != 0xC1 && op != 0x66 &&
        op != 0x99 && op != 0xFF) {
        bad(c, "nor: command in the OTP mode", 0);
        return;
    }
    if (c->vol_en && op != 0x01 && op != 0x31 && op != 0x11)
        c->vol_en = 0;
    if (c->reset_en && op != 0x99)
        c->reset_en = 0;
    switch (op) {
    case 0x03: form(c, 3, 1, 0, 1, 1); break;
    case 0x0B: case 0x48: case 0x5A: case 0x4B: form(c, 3, 1, 8, 1, 1); break;
    case 0x3B: form(c, 3, 1, 8, 2, 1); break;
    case 0x6B: form(c, 3, 1, 8, 4, 1); break;
    case 0xEB:
        form(c, 3, 4, (p->dc == 2 && (c->vv[1] & 0x10)) || (p->dc == 3 && (c->vv[2] & 0x01)) ? 10 : 6, 4, 1);
        break;
    case 0x02: case 0x42: form(c, 3, 1, 0, 1, 0); break;
    case 0x32: form(c, 3, 1, 0, 4, 0); break;
    case 0x38: form(c, 3, 4, 0, 4, 0); break;
    case 0x20: case 0x52: case 0xD8: case 0x81: case 0x44: case 0x36: case 0x39: form(c, 3, 1, 0, 0, 0); break;
    case 0x3D: form(c, 3, 1, 0, 1, 1); break;
    case 0xE0: form(c, 4, 1, 0, 1, 1); break;
    case 0xE1: form(c, 4, 1, 0, 1, 0); break;
    case 0x01: case 0x31: case 0x11: form(c, 0, 1, 0, 1, 0); break;
    case 0x05: case 0x35: case 0x15: case 0x2B: case 0x9F: form(c, 0, 1, 0, 1, 1); break;
    case 0xFF: case 0xAB: return;                       /* whatever follows does not matter / 뒤에 무엇이 오든 상관없다. */
    default:   form(c, 0, 1, 0, 0, 0); break;
    }
    c->phase = c->alen ? PH_ADDR : c->dlines == 0u ? PH_DONE : c->dout ? PH_OUT : PH_IN;
}

/* ---- data out ---------------------------------------------------------------------------------------
 * 데이터 출력 */
static uint8_t sfdp_byte(const struct nor_chip *c, uint32_t a)
{
    static const uint8_t head[16] = { 'S', 'F', 'D', 'P', 6, 1, 0, 0xFF, 0x00, 6, 1, 16, 0x30, 0, 0, 0xFF };
    uint32_t bits = c->size * 8u - 1u;

    if (c->sfdp != NULL)
        return a < 64u ? c->sfdp[a] : 0xFF;
    if (!c->p->sfdp)
        return 0xFF;
    if (a < 16u)
        return head[a];
    if (a == 0x30u)
        return 0xE5;                                    /* 4 KiB erase: yes ... / 4 KiB 지우기를 지원한다. */
    if (a == 0x31u)
        return 0x20;                                    /* ... by 20h / 20h 명령을 쓴다. */
    if (a >= 0x34u && a < 0x38u)
        return (uint8_t)(bits >> (8u * (a - 0x34u)));
    return 0xFF;
}

static uint8_t next_out(struct nor_chip *c)
{
    const struct nor_chip_part *p = c->p;
    uint32_t n = c->nout++, a = c->addr, k;
    uint8_t v;

    switch (c->op) {
    case 0x9F: return p->id[n % 3u];
    case 0x05: v = (uint8_t)((c->vv[0] & 0xFCu) | (c->wel ? 2 : 0) | (nor_chip_busy(c) ? 1 : 0)); break;
    case 0x35: v = (uint8_t)(c->vv[1] | (p->fail2 && c->fail ? 4 : 0)); break;
    case 0x15:
        v = p->maker == 'M' && (n & 1u) ? (p->cr2 ? c->vv[2] : 0xFFu) : p->maker == 'M' ? c->vv[1] : p->w11 || p->cr31 ? c->vv[2] : 0xFFu;
        break;
    case 0x2B: return (uint8_t)(c->scur | (c->fail ? 0x60 : 0));
    case 0x4B: return (uint8_t)(0xA0u + n % p->uid);
    case 0x5A: return sfdp_byte(c, a + n);
    case 0x3D: return *unit(c, a);
    case 0xE0: return *unit(c, a) ? 0xFF : 0x00;
    case 0x48:
        k = (a >> 12) - p->sec0;
        if (n == 0u)
            judge_sec(c, k);
        if (k >= p->nsec || (a & 0xFFFu) + n >= p->secsz) {
            if ((a & 0xFFFu) + n != p->secsz || k >= p->nsec)
                bad(c, "nor: read beyond a security register", a + n);
            return 0xFF;
        }
        return c->sec[k][(a & 0xFFFu) + n];
    default:
        if (c->otp_mode) {
            if (a + n >= p->otp * 512u) {
                bad(c, "nor: read beyond the OTP area", a + n);
                return 0xFF;
            }
            return c->sec[(a + n) / 512u][(a + n) & 511u];
        }
        if (n == 0u ? a >= c->size : a < c->size && n == c->size - a)      /* once in each command / 명령마다 한 번 */
            judge(c, a, n + 1u, 0);
        return c->mem[(a + n) % c->size];
    }
    v |= c->noise[c->op == 0x05 ? 0 : c->op == 0x35 || (p->maker == 'M' && (n & 1u) == 0u) ? 1 : 2];      /* the status registers
         * 상태 레지스터 */
    if (c->misread != 0u && --c->misread == 0u)
        v = rnd(c) & 1u ? 0xFFu : (uint8_t)(v | (rnd(c) & 0xFEu));
    return v;
}

/* ---- the end of a command ---------------------------------------------------------------------------
 * 명령 종료 */
static int enabled(struct nor_chip *c)
{
    if (!c->wel) {
        bad(c, "nor: no write enable before the command", c->addr);
        return 0;
    }
    c->wel = 0;
    return 1;
}

static void refuse(struct nor_chip *c) { c->fail = 1; }

static void program(struct nor_chip *c)
{
    uint32_t i, a = c->addr, n = c->nin, k;
    uint8_t *cell;

    c->writes++;
    if (!enabled(c) || n == 0u)
        return;
    if ((a & 255u) + n > 256u)
        bad(c, "nor: program across the end of a page", (a & 255u) + n);
    c->fail = 0;
    if (c->fail_next) {
        c->fail_next = 0;
        refuse(c);
        return;
    }
    if (c->op == 0x42) {
        k = (a >> 12) - c->p->sec0;
        judge_sec(c, k);
        if (k >= c->p->nsec || (a & 0xFFFu) >= c->p->secsz) {
            bad(c, "nor: program beyond the security registers", a);
            return;
        }
        if (c->vv[1] >> (c->p->lb0 + k) & 1u) {
            refuse(c);
            return;
        }
        cell = &c->sec[k][a & 0xF00u];
    } else if (c->otp_mode) {
        k = a / 512u;
        if (a >= c->p->otp * 512u) {
            bad(c, "nor: program beyond the OTP area", a);
            return;
        }
        if ((c->scur & (k ? 1u : 2u)) || (c->p->otp == 1 && (c->scur & 1u))) {
            refuse(c);
            return;
        }
        cell = &c->sec[k][a & 256u];
    } else {
        judge(c, a, n, 1);
        a %= c->size;
        if (nor_chip_protected(c, a, n)) {
            refuse(c);
            return;
        }
        cell = &c->mem[a & ~255u];
    }
    for (i = n > 256u ? n - 256u : 0u; i < n; i++)
        cell[(a + i) & 255u] &= c->in[i & 255u];
    work(c, c->t_pp, a, c->otp_mode || c->op == 0x42 ? 0u : n);
}

static void erase(struct nor_chip *c, uint32_t a, uint32_t n, uint32_t us)
{
    c->writes++;
    if (!enabled(c))
        return;
    if (c->otp_mode)
        bad(c, "nor: erase in the OTP mode", a);
    if ((a & (n - 1u)) != 0u)
        bad(c, "nor: the address of an erase is not on its unit", a);
    judge(c, a & ~(n - 1u), n, 1);
    a = a % c->size & ~(n - 1u);
    c->fail = 0;
    if (nor_chip_protected(c, a, n) || c->fail_next) {
        c->fail_next = 0;
        refuse(c);
        return;
    }
    memset(c->mem + a, 0xFF, n);
    work(c, us, a, n);
}

static void once(struct nor_chip *c, uint8_t bit)
{
    if (!enabled(c))
        return;
    if ((c->scur & bit) == 0u)
        c->one_time_sets++;
    c->scur |= bit;
    if (bit == 0x80u)
        memset(c->lock, 1, sizeof c->lock);
    work(c, c->t_w, 0, 0);
}

static void unit_set(struct nor_chip *c, int lock)
{
    if (c->stuck_unit == 0u || unit(c, c->addr) != unit(c, c->stuck_unit))
        *unit(c, c->addr) = (uint8_t)(lock != 0);
}

static void execute(struct nor_chip *c)
{
    uint32_t k;

    switch (c->op) {
    case 0x06: if (!c->no_wel) c->wel = 1; break;
    case 0x50: c->vol_en = 1; break;
    case 0x66: c->reset_en = 1; break;
    case 0x99:
        if (c->reset_en) {
            to_stored(c);
            c->deaf_until = c->env->now_us(c->env->host) + c->t_rst;
        }
        break;
    case 0xB1: c->otp_mode = 1; break;
    case 0xC1: c->otp_mode = 0; break;
    case 0x01: case 0x31: case 0x11: sr_command(c); break;
    case 0x02: case 0x32: case 0x38: case 0x42: program(c); break;
    case 0x20: erase(c, c->addr, 0x1000, c->t_4k); break;
    case 0x52: erase(c, c->addr, 0x8000, c->t_64k); break;
    case 0xD8: erase(c, c->addr, 0x10000, c->t_64k); break;
    case 0xC7: erase(c, 0, c->size, c->t_chip); break;
    case 0x81: erase(c, c->addr, c->p->cr31 && (c->vv[2] & 0x80u) ? 512 : 256, c->t_4k); break;
    case 0x44:
        k = (c->addr >> 12) - c->p->sec0;
        judge_sec(c, k);
        if (!enabled(c))
            break;
        c->fail = 0;
        if (k >= c->p->nsec)
            bad(c, "nor: erase beyond the security registers", c->addr);
        else if (c->vv[1] >> (c->p->lb0 + k) & 1u)
            refuse(c);
        else {
            memset(c->sec[k], 0xFF, sizeof c->sec[k]);
            work(c, c->t_4k, 0, 0);
        }
        break;
    case 0x36: case 0x39: if (enabled(c)) unit_set(c, c->op == 0x36); break;
    case 0x7E: case 0x98:
        if (!units_on(c))
            bad(c, "nor: individual locks are not in force", 0);
        if (enabled(c))
            memset(c->lock, c->op == 0x7E, sizeof c->lock);
        break;
    case 0xE1:
        if (!units_on(c))
            bad(c, "nor: individual locks are not in force", c->addr);
        if (enabled(c))
            unit_set(c, c->in[0] == 0xFFu);
        break;
    case 0x68: once(c, 0x80u); break;
    case 0x2F: once(c, 0x02u); break;
    default: break;
    }
}

/* ---- pins -------------------------------------------------------------------------------------------
 * 핀 */
static void select_(struct spi_slave *s, int on, uint32_t mode, uint32_t hz)
{
    struct nor_chip *c = (struct nor_chip *)s;

    if (c->dead || c->absent)
        return;
    if (on) {
        if (mode != 0u && mode != 3u)
            bad(c, "nor: clock mode", mode);
        c->cycles++;
        c->selected = 1;
        c->hz = hz;
        c->op = 0;
        c->phase = PH_OP;
        c->nbits = c->shift = c->nin = c->nout = c->outbits = c->addr = c->clocks = 0;
        c->mode_byte = 0;
        if (c->continuous) {
            c->op = 0xEB;
            form(c, 3, 4, 6, 4, 1);
            c->phase = PH_ADDR;
        }
        return;
    }
    if (!c->selected)
        return;
    c->selected = 0;
    if (c->phase == PH_DONE || (c->phase == PH_IN && c->nbits == 0u && c->nin != 0u))
        execute(c);                         /* only on a byte border / 바이트 경계에서만 가능하다. */
    else if (c->phase == PH_IN || c->phase == PH_ADDR || c->phase == PH_OP || c->phase == PH_DUMMY)
        bad(c, "nor: chip select released in the middle of a command", c->clocks);
}

static uint32_t clock_(struct spi_slave *s, uint32_t out, uint32_t driven)
{
    struct nor_chip *c = (struct nor_chip *)s;
    uint32_t lv = (out & driven) | (~driven & 15u), mask, v;
    int last = c->cut != 0u && --c->cut == 0u;

    if (c->dead)
        return 15u;
    if (c->absent)
        return c->absent == 2 ? out & driven : lv;
    if (!c->selected)
        return lv;
    c->clocks++;
    switch (c->phase) {
    case PH_OP:
        c->shift = c->shift << 1 | (lv & 1u);
        if (++c->nbits == 8u) {
            c->op = (uint8_t)c->shift;
            c->nbits = 0;
            decode(c);
        }
        break;
    case PH_ADDR:
        if (driven != (c->alines == 1u ? 1u : 15u))
            bad(c, "nor: address on the wrong number of lines", driven);
        c->addr = c->addr << c->alines | (lv & ((1u << c->alines) - 1u));
        c->nbits += c->alines;
        if (c->nbits == 8u * c->alen) {
            c->nbits = 0;
            c->phase = c->dummy ? PH_DUMMY : c->dlines == 0u ? PH_DONE : c->dout ? PH_OUT : PH_IN;
        }
        break;
    case PH_DUMMY:
        if (c->op == 0xEBu && c->nbits < 2u) {
            c->mode_byte = (uint8_t)(c->mode_byte << 4 | (lv & 15u));
            if (c->nbits == 1u) {
                c->continuous = c->p->maker == 'M' ? ((c->mode_byte >> 4 ^ c->mode_byte) & 15u) == 15u : (c->mode_byte >> 4 & 3u) == 2u;
                if (c->mode_byte != 0xFFu)
                    c->bad_mode_bytes++;
            }
        }
        if (++c->nbits == c->dummy) {
            c->nbits = 0;
            c->phase = PH_OUT;
        }
        break;
    case PH_OUT:
        if (c->outbits == 0u) {
            c->out = next_out(c);
            c->outbits = 8;
        }
        c->outbits = (uint8_t)(c->outbits - c->dlines);
        v = (uint32_t)c->out >> c->outbits & ((1u << c->dlines) - 1u);
        mask = c->dlines == 1u ? 2u : (1u << c->dlines) - 1u;
        if ((driven & mask) != 0u)
            bad(c, "nor: controller and chip drive the same line", driven);
        lv = (lv & ~mask) | (c->dlines == 1u ? v << 1 : v);
        break;
    case PH_IN:
        if (driven != (c->dlines == 1u ? 1u : 15u))
            bad(c, "nor: data on the wrong number of lines", driven);
        c->shift = c->shift << c->dlines | (lv & ((1u << c->dlines) - 1u));
        c->nbits += c->dlines;
        if (c->nbits == 8u) {
            c->in[c->nin++ & 255u] = (uint8_t)c->shift;
            c->nbits = 0;
        }
        break;
    case PH_DONE:
        bad(c, "nor: a clock behind the end of the command", c->clocks);
        c->phase = PH_IGNORE;                               /* not executed / 실행되지 않았다. */
        break;
    default:
        break;
    }
    if (last) {
        if (!c->cut_low) {
            uint32_t was = c->violations;

            /* Released in the middle: whatever is on a byte border is executed, as on the chip.
             * 중간에 선택을 해제해도 실제 칩처럼 바이트 경계에 맞는 명령은 실행한다. */
            if (c->phase == PH_DONE || (c->phase == PH_IN && c->nbits == 0u && c->nin != 0u))
                select_(s, 0, 0, 0);
            c->selected = 0;
            c->violations = was;
        }
        c->cut_busy = (uint8_t)nor_chip_busy(c);
        c->dead = 1;
    }
    return lv;
}

uint8_t nor_chip_byte(struct nor_chip *c, uint8_t tx)
{
    uint32_t i, rx = 0;

    for (i = 0; i < 8u; i++)
        rx = rx << 1 | (clock_(&c->pins, tx >> (7u - i) & 1u, 1u) >> 1 & 1u);
    return (uint8_t)rx;
}

void nor_chip_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct nor_chip *c = model;
    uint32_t n;

    memset(c, 0, sizeof *c);
    c->pins.select = select_;
    c->pins.clock = clock_;
    c->env = env;
    c->p = &nor_chip_parts[cfg->param[0]];
    n = c->p->log2size != 0u ? c->p->log2size : c->p->id[2];
    c->size = 1u << n;
    c->mem = cfg->link[0];
    c->seed = 1u;
    c->t_rst = 30;
    c->t_w = 5000;
    c->t_pp = 400;
    c->t_4k = c->p->page ? 8000 : 45000;
    c->t_64k = c->p->page ? 8000 : 150000;
    c->t_chip = c->p->page ? 20000 : 40000000;
    if (cfg->param[1] == 0u)
        memset(c->mem, 0xFF, c->size);
    memset(c->sec, 0xFF, sizeof c->sec);
    to_stored(c);
}

const struct kw_sim_model_desc nor_chip_model_desc = { "nor_chip", sizeof(struct nor_chip), NULL, nor_chip_init };
