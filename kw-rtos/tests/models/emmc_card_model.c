/* The eMMC device of emmc_card_model.h. "[n]" is byte n of EXT_CSD.
 * emmc_card_model.h의 eMMC 장치다. [n]은 EXT_CSD의 n번 바이트다. */
#include <string.h>
#include "emmc_card_model.h"

/* Device status.
 * 장치 상태 */
#define ST_OUT_OF_RANGE  0x80000000u
#define ST_MISALIGN      0x40000000u
#define ST_BLOCK_LEN     0x20000000u
#define ST_ERASE_SEQ     0x10000000u
#define ST_ERASE_PARAM   0x08000000u
#define ST_WP_VIOLATION  0x04000000u
#define ST_COM_CRC       0x00800000u
#define ST_ILLEGAL       0x00400000u
#define ST_ECC_FAILED    0x00200000u
#define ST_ERROR         0x00080000u
#define ST_ERASE_RESET   0x00002000u
#define ST_READY         0x00000100u
#define ST_SWITCH_ERROR  0x00000080u

#define OPEN_ENDED       0xFFFFFFFFu
#define IDENT_HZ         400000u
#define FIRST_US         1000u          /* from the start of the clock to the first command, and at least FIRST_CLOCKS
                                         * 클록 시작부터 첫 명령까지 걸리는 시간이다. 최소 FIRST_CLOCKS 주기도 충족해야 한다. */
#define FIRST_CLOCKS     74u
#define LAST_CLOCKS      8u             /* the clock goes on so long behind a transaction
                                         * 트랜잭션 뒤에도 이만큼 클록을 유지한다. */

/* Bytes of EXT_CSD that a host can write, by the way each bit behaves: `p` is cleared by every reset, CMD0 included, `c` by
 * RST_n and power only, `nv` stays, `otp` can be programmed once. Every other byte is read-only.
 * 호스트가 쓸 수 있는 EXT_CSD 바이트를 비트별 동작에 따라 구분한다. p는 CMD0을 포함해 리셋할 때마다 지워지고 c는 RST_n과 전원
 * 리셋 때만 지워진다. nv는 유지되고 otp는 한 번만 프로그램할 수 있다. 이외의 바이트는 모두 읽기 전용이다. */
static const struct cell {
    uint8_t index, p, c, nv, otp, write_only;
} cells[] = {
    { 32, 0x03, 0, 0, 0, 1 },           /* FLUSH_CACHE / FLUSH_CACHE 실행 */
    { 33, 0x01, 0, 0, 0, 0 },           /* CACHE_CTRL / CACHE_CTRL 캐시 제어 */
    { 34, 0xFF, 0, 0, 0, 0 },           /* POWER_OFF_NOTIFICATION / POWER_OFF_NOTIFICATION 전원 차단 통지 */
    { 59, 0x01, 0, 0, 0, 0 },           /* CLASS_6_CTRL / CLASS_6_CTRL 클래스 6 제어 */
    { 161, 0x01, 0, 0, 0, 0 },          /* HPI_MGMT / HPI_MGMT HPI 관리 */
    { 162, 0, 0, 0, 0x03, 0 },          /* RST_n_FUNCTION / RST_n_FUNCTION 리셋 핀 기능 */
    { 163, 0, 0, 0x02, 0x01, 0 },       /* BKOPS_EN / BKOPS_EN 백그라운드 작업 활성화 */
    { 164, 0xFF, 0, 0, 0, 1 },          /* BKOPS_START / BKOPS_START 백그라운드 작업 시작 */
    { 165, 0xFF, 0, 0, 0, 1 },          /* SANITIZE_START / SANITIZE_START 데이터 완전 삭제 시작 */
    { 167, 0, 0, 0, 0xFF, 0 },          /* WR_REL_SET / WR_REL_SET 신뢰성 쓰기 설정 */
    { 169, 0, 0, 0, 0x01, 0 },          /* FW_CONFIG / FW_CONFIG 펌웨어 설정 */
    { 171, 0x05, 0x08, 0, 0xD0, 0 },    /* USER_WP / USER_WP 사용자 영역 쓰기 보호 */
    { 173, 0, 0xCB, 0, 0x14, 0 },       /* BOOT_WP / BOOT_WP 부팅 영역 쓰기 보호 */
    { 175, 0x01, 0, 0, 0, 0 },          /* ERASE_GROUP_DEF / ERASE_GROUP_DEF 설정 */
    { 177, 0, 0, 0x1F, 0, 0 },          /* BOOT_BUS_CONDITIONS / BOOT_BUS_CONDITIONS 부팅 버스 조건 */
    { 178, 0, 0x01, 0, 0x10, 0 },       /* BOOT_CONFIG_PROT / BOOT_CONFIG_PROT 부팅 설정 보호 */
    { 179, 0x07, 0, 0x78, 0, 0 },       /* PARTITION_CONFIG / PARTITION_CONFIG 파티션 설정 */
    { 183, 0xFF, 0, 0, 0, 1 },          /* BUS_WIDTH / BUS_WIDTH 버스 폭 */
    { 185, 0xFF, 0, 0, 0, 0 },          /* HS_TIMING / HS_TIMING 고속 타이밍 */
    { 187, 0x0F, 0, 0, 0, 0 },          /* POWER_CLASS / POWER_CLASS 전력 등급 */
};
#define NCELLS (sizeof cells / sizeof cells[0])

static void violation(struct emmc_card *c, const char *what, uint32_t a, uint32_t b)
{
    c->violations++;
    c->what = what;
    if (c->env != NULL)
        c->env->violation(c->env->host, what, a, b);
}

/* The n-th event: counts down and says when it is there.
 * n번째 이벤트까지 남은 횟수를 줄이면서 해당 차례가 되면 알린다. */
static int hit(int32_t *n)
{
    return *n >= 0 && (*n)-- == 0;
}

/* Has the clock run for less than n periods since then?
 * 그 시점부터 클록이 n주기 미만으로 동작했는지 확인한다. */
static int within(const struct emmc_card *c, uint64_t since, uint32_t n)
{
    return (c->now - since) * c->hz < n * 1000000ull;
}

static void note(struct emmc_card *c, uint8_t what, uint32_t arg)
{
    if (c->nlog < EMMC_LOG_MAX)
        c->log[c->nlog] = (struct emmc_card_event){ .us = c->now, .arg = arg, .hz = c->hz, .what = what, .width = c->width,
                                                    .hs = c->hs };
    c->nlog++;
}

/* ---- storage ----
 * 저장 공간 */
static uint32_t area_blocks(const struct emmc_card *c, uint32_t area)
{
    return area == 0u ? c->cfg.sec_count : area <= 2u ? c->cfg.boot_mult * 256u : 0u;
}

/* Where a block lies in the pool, or NULL when its piece does not exist.
 * 풀 안의 블록 위치다. 해당 조각이 없으면 NULL이다. */
static uint8_t *find(const struct emmc_card *c, uint32_t area, uint32_t block)
{
    uint32_t id = area << 28 | block / EMMC_CHUNK_BLOCKS, i;

    for (i = 0; i < c->nchunks; i++)
        if (c->chunk[i] == id)
            return c->cfg.pool + (size_t)i * EMMC_CHUNK_BYTES + block % EMMC_CHUNK_BLOCKS * 512u;
    return NULL;
}

void emmc_card_peek(const struct emmc_card *c, uint32_t area, uint32_t block, uint8_t out[512])
{
    const uint8_t *p = find(c, area, block);

    if (p != NULL)
        memcpy(out, p, 512);
    else
        memset(out, 0, 512);
}

void emmc_card_poke(struct emmc_card *c, uint32_t area, uint32_t block, const uint8_t in[512])
{
    uint8_t *p = find(c, area, block);

    if (p == NULL) {
        if (c->nchunks == c->cfg.pool_chunks || c->nchunks == EMMC_CHUNKS_MAX) {
            violation(c, "eMMC: the pool of the test is full", area, block);
            return;
        }
        memset(c->cfg.pool + (size_t)c->nchunks * EMMC_CHUNK_BYTES, 0, EMMC_CHUNK_BYTES);
        c->chunk[c->nchunks++] = area << 28 | block / EMMC_CHUNK_BLOCKS;
        p = find(c, area, block);
    }
    memcpy(p, in, 512);
}

/* The cache: new data go to the pool at once, and what the medium still holds is kept here until a flush.
 * 캐시다. 새 데이터는 즉시 풀에 넣고 매체에 아직 남아 있는 기존 데이터는 플러시할 때까지 여기에 보관한다. */
static uint32_t cache_find(const struct emmc_card *c, uint32_t block)
{
    uint32_t i;

    for (i = 0; i < c->ncached && c->cached[i] != block; i++)
        ;
    return i;
}

static void cache_forget(struct emmc_card *c, uint32_t i)
{
    c->ncached--;
    memmove(&c->cached[i], &c->cached[i + 1u], (c->ncached - i) * sizeof c->cached[0]);
    memmove(&c->old[i], &c->old[i + 1u], (c->ncached - i) * sizeof c->old[0]);
}

static void cache_lose(struct emmc_card *c)
{
    uint32_t i;

    for (i = 0; i < c->ncached; i++)
        emmc_card_poke(c, 0, c->cached[i], c->old[i]);
    c->ncached = 0;
}

static int cache_takes(const struct emmc_card *c)
{
    return c->area == 0u && (c->ext_csd[33] & 1u) && !c->xfer_rel;      /* boot areas and reliable writes go past it
         * 부팅 영역과 신뢰성 쓰기는 캐시를 거치지 않는다. */
}

static void store(struct emmc_card *c, const uint8_t in[512])
{
    uint32_t i;

    if (c->area == 0u) {
        i = cache_find(c, c->next);
        if (cache_takes(c) && i == c->ncached) {
            if (c->ncached == EMMC_CACHE_BLOCKS)
                cache_forget(c, 0);                     /* full: the oldest block goes to the medium
                                                         * 가득 차면 가장 오래된 블록을 매체에 기록한다. */
            c->cached[c->ncached] = c->next;
            emmc_card_peek(c, 0, c->next, c->old[c->ncached]);
            c->ncached++;
        } else if (!cache_takes(c) && i < c->ncached) {
            cache_forget(c, i);
        }
    }
    emmc_card_poke(c, c->area, c->next, in);
}

/* ---- state ----
 * 상태 */
/* Time has come to `now`.
 * 시간이 now에 도달했다. */
static void advance(struct emmc_card *c, uint64_t now)
{
    if (now > c->now)
        c->now = now;
    if (c->busy && !c->stuck && c->hz != 0u && c->now >= c->busy_until) {
        c->busy = 0;
        c->quiet_since = c->busy_until;
        if (c->state == EMMC_PRG)
            c->state = EMMC_TRAN;
        else if (c->state == EMMC_DIS)
            c->state = EMMC_STBY;
    }
}

static void begin_busy(struct emmc_card *c)
{
    c->busy = 1;
    c->busy_until = c->now + c->fault.busy_us;
    if (c->state == EMMC_PRG && c->fault.stuck_prg != 0u) {
        c->stuck = 1;
        if (c->fault.stuck_prg != 0xFFu)
            c->fault.stuck_prg--;
    }
}

static void reset(struct emmc_card *c, int by_cmd0)
{
    uint32_t i;

    for (i = 0; i < NCELLS; i++)
        c->ext_csd[cells[i].index] &= (uint8_t)~(cells[i].p | (by_cmd0 ? 0u : cells[i].c));
    cache_lose(c);
    c->state = EMMC_IDLE;
    c->busy = c->stuck = 0;
    c->rca = 1;
    c->latched = 0;
    c->cmd1_arg = 0;
    c->count_valid = 0;
    c->left = 0;
    c->erase_step = 0;
}

/* Nothing answers: no device, no supply, or the supply still rises.
 * 장치가 없거나 전원이 공급되지 않거나 전압이 아직 올라가는 중이어서 응답이 없다. */
static int dead(struct emmc_card *c)
{
    if (!c->on_known) {
        c->on_known = 1;
        c->on_since = c->now;
    }
    return c->fault.absent || !c->powered || c->now - c->on_since < c->fault.silent_us;
}

/* A block on the data lines arrives as it was sent: 0, or 1: it does not.
 * 데이터 라인의 블록이 보낸 그대로 도착하면 0, 아니면 1이다. */
static int lines_spoil(struct emmc_card *c)
{
    static const uint8_t lines[8] = { 1, 4, 8, 0, 0, 4, 8, 0 };         /* by [183] / [183]에 따라 결정한다. */
    uint32_t used = c->width == 8u ? 0xFFu : c->width == 4u ? 0x0Fu : 0x01u;

    if (c->width != lines[c->ext_csd[183] & 7u] || (c->hs != 0u) != ((c->ext_csd[185] & 15u) == 1u)) {
        violation(c, "eMMC: data on another width or timing than the device was switched to", c->width, c->hs);
        return 1;
    }
    return (c->fault.broken_line_mask & used) != 0u;
}

static uint32_t clock_limit(const struct emmc_card *c)
{
    if (c->state < EMMC_STBY)
        return IDENT_HZ;
    if ((c->ext_csd[185] & 15u) == 1u)
        return c->ext_csd[196] & 2u ? 52000000u : 26000000u;
    return (c->csd[3] & 0xFFu) == 0x32u ? 26000000u : 20000000u;        /* TRAN_SPEED / TRAN_SPEED 값 */
}

/* ---- commands ----
 * 명령 */
static int r1(struct emmc_card *c, uint32_t resp[4], uint32_t now_bits)
{
    resp[0] = c->latched | now_bits | (uint32_t)c->state << 9 | (c->busy ? 0u : ST_READY);
    c->latched = 0;                     /* told, whether the host understands the response or not
                                         * 호스트가 응답을 이해했는지와 무관하게 알렸다. */
    return EMMC_RSP_48;
}

static int illegal(struct emmc_card *c)
{
    c->latched |= ST_ILLEGAL;
    return EMMC_RSP_NONE;
}

/* Is `now` a value that the byte may get? `old` is what it holds.
 * now가 이 바이트에 쓸 수 있는 값인지 확인한다. old는 기존 값이다. */
static int value_ok(const struct emmc_card *c, uint8_t index, uint8_t old, uint8_t now)
{
    uint8_t type = c->ext_csd[196];

    switch (index) {
    case 32:
    case 33:
        return c->ext_csd[192] >= 6u && (c->cfg.has_cache || !(now & 1u));
    case 34:                            /* once it is not 0 it cannot go back; the first value is POWERED_ON [A]
                                         * 0이 아닌 값을 한 번 설정하면 0으로 되돌릴 수 없다. 첫 값은 POWERED_ON이다 [A]. */
        return c->ext_csd[192] >= 6u && now <= 4u && (old != 0u ? now != 0u : now <= 1u);
    case 173:                           /* B_PWR_WP_DIS: no protection until power-off any more
                                         * B_PWR_WP_DIS는 전원을 끌 때까지 유지되는 쓰기 보호를 더 이상 적용할 수 없게 한다. */
        return !(~old & now & 1u) || !(old & 0x40u);
    case 179:
        now &= 7u;
        return now == 0u || (now <= 2u && c->cfg.boot_mult != 0u) || (now == 3u && c->ext_csd[168] != 0u);
    case 183:
        return now <= 2u || ((now == 5u || now == 6u) && (type & 0x0Cu) && c->ext_csd[185] == 1u);
    case 185:                           /* driver strength 0 only / 구동 강도 0만 지원한다. */
        return now == 0u || (now == 1u && (type & 0x03u)) || (now == 2u && (type & 0x30u)) || (now == 3u && (type & 0xC0u));
    default:
        return 1;
    }
}

/* CMD6 on one byte: 0, or 1: SWITCH_ERROR and the byte is unchanged.
 * 한 바이트에 CMD6을 실행한다. 결과가 0이면 정상이고 1이면 SWITCH_ERROR가 발생하며 바이트는 바뀌지 않는다. */
static int ext_csd_write(struct emmc_card *c, uint32_t access, uint8_t index, uint8_t value)
{
    const struct cell *cell = NULL;
    uint8_t old = c->ext_csd[index], now;
    uint32_t i;

    for (i = 0; i < NCELLS; i++)
        if (cells[i].index == index)
            cell = &cells[i];
    if (cell == NULL) {
        violation(c, "eMMC: CMD6 for a read-only byte of EXT_CSD", index, value);
        return 1;
    }
    now = access == 1u ? old | value : access == 2u ? old & (uint8_t)~value : value;
    if (index == 179u && (access == 3u || (value & 0xF8u)))
        violation(c, "eMMC: CMD6 touches the boot source in PARTITION_CONFIG", access, value);
    if (index == 179u && (now & 7u) == 3u)
        violation(c, "eMMC: the RPMB is selected", access, value);
    i = (uint32_t)(cell - cells);
    if (cell->otp & (access == 3u ? 0xFFu : value))
        violation(c, "eMMC: CMD6 programs a bit that can be programmed only once", index, value);
    if (index == c->fault.switch_error_index)
        return 1;
    if (((now ^ old) & (uint8_t)~(cell->p | cell->c | cell->nv | cell->otp)) || !value_ok(c, index, old, now))
        return 1;
    if ((now ^ old) & cell->otp) {
        if (c->otp_done & 1u << i)
            return 1;
        c->otp_done |= 1u << i;
    }
    if (index == 32u || (index == 33u && !(now & 1u))) {        /* the cache is flushed, or switched off, which flushes it
                                                                 * 캐시를 플러시하거나 끈다. 끌 때도 플러시한다. */
        if (c->fault.flush_fails && c->ncached != 0u) {
            c->latched |= ST_ERROR;
            return 0;
        }
        if (c->fault.flush_loses && c->ncached != 0u) {
            c->fault.flush_loses = 0;
            cache_lose(c);
            c->latched |= ST_ERROR;
            return 0;
        }
        if (index == 33u || (now & 1u))
            c->ncached = 0;
    }
    c->ext_csd[index] = now;
    if (index == 32u || index == 164u || index == 165u)
        c->ext_csd[index] = 0;          /* a trigger, no setting / 설정값이 아닌 실행 트리거다. */
    return 0;
}

static int do_switch(struct emmc_card *c, uint32_t arg, uint32_t resp[4])
{
    uint32_t access = arg >> 24 & 3u;

    r1(c, resp, 0);
    c->state = EMMC_PRG;
    if (arg >> 26 || (access != 0u && ext_csd_write(c, access, (uint8_t)(arg >> 16), (uint8_t)(arg >> 8))))
        c->latched |= ST_SWITCH_ERROR;
    begin_busy(c);
    return EMMC_RSP_48;
}

static int do_select(struct emmc_card *c, uint32_t arg, uint32_t resp[4])
{
    if (arg >> 16 == c->rca) {
        if (c->state != EMMC_STBY && c->state != EMMC_DIS)
            return illegal(c);
        r1(c, resp, 0);
        c->state = c->state == EMMC_STBY ? EMMC_TRAN : EMMC_PRG;
        return EMMC_RSP_48;
    }
    if (c->state == EMMC_RCV)
        return illegal(c);
    if (c->state == EMMC_PRG)           /* deselected: silent / 선택이 해제돼 응답하지 않는다. */
        c->state = EMMC_DIS;
    else if (c->state != EMMC_DIS)
        c->state = EMMC_STBY;
    return EMMC_RSP_NONE;
}

/* Is a boot area write protected: by the test, or by the host in BOOT_WP, until power-off or for good? Bit 7 of that byte: for one
 * area only.
 * 테스트나 호스트의 BOOT_WP 설정으로 부팅 영역이 전원 차단 시점까지 또는 영구적으로 쓰기 보호되는지 확인한다. 해당 바이트의
 * 비트 7은 한 영역에만 적용한다는 뜻이다. */
static int protected(const struct emmc_card *c, uint32_t area)
{
    uint8_t wp = c->ext_csd[173];

    if (area == 0u)
        return 0;
    if (c->cfg.boot_wp >> (area - 1u) & 1u)
        return 1;
    return ((wp & 1u) && (!(wp & 0x80u) || (wp >> 1 & 1u) == area - 1u)) || ((wp & 4u) && (!(wp & 0x80u) || (wp >> 3 & 1u) == area - 1u));
}

/* A command for the blocks [block, block + count) of the selected area, count not 0.
 * 선택한 영역의 [block, block + count) 블록에 대한 명령이다. count는 0이 아니다. */
static void judge(struct emmc_card *c, uint8_t index, uint32_t block, uint32_t count, int write)
{
    uint32_t area = c->ext_csd[179] & 7u, all = area_blocks(c, area);

    if (block >= all || count > all - block)
        violation(c, "eMMC: a command behind the end of the area", index, block);
    else if (write && area == c->forbid_area && block < c->forbid_hi && block + count > c->forbid_lo &&
             c->forbid_lo < c->forbid_hi)
        violation(c, "eMMC: a write to a forbidden range", index, block);
}

void emmc_card_no_transfer(struct emmc_card *c) { c->count_told = 0; }

void emmc_card_forbid(struct emmc_card *c, uint32_t area, uint32_t lo, uint32_t hi)
{
    c->forbid_area = (uint8_t)area;
    c->forbid_lo = lo;
    c->forbid_hi = hi;
}

/* The block that an address names; adds the bits of a bad one to *bits.
 * 주소가 가리키는 블록을 구한다. 잘못된 주소면 *bits에 오류 비트를 추가한다. */
static uint32_t block_of(const struct emmc_card *c, uint32_t arg, uint32_t *bits)
{
    uint32_t block = arg;

    if (c->cfg.byte_addressed) {
        if (arg % 512u)
            *bits |= ST_MISALIGN;
        block = arg / 512u;
    }
    if (block >= area_blocks(c, c->ext_csd[179] & 7u))
        *bits |= ST_OUT_OF_RANGE;
    return block;
}

/* CMD17, 18, 24, 25.
 * CMD17, 18, 24, 25 명령 */
static int do_transfer(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4])
{
    int multi = index == 18u || index == 25u, write = index >= 24u;
    uint32_t bits = 0, area = c->ext_csd[179] & 7u, count = multi && c->count_valid ? c->count & 0xFFFFu : 0u, block;

    if (c->state != EMMC_TRAN || area > 2u || (c->ext_csd[61] == 1u && !multi))
        return illegal(c);
    block = block_of(c, arg, &bits);
    judge(c, index, block, count != 0u ? count : 1u, write);
    if (c->ext_csd[61] == 1u && ((block | count) & 7u))
        bits |= ST_MISALIGN;
    if (hit(&c->fault.range_err_cmd))
        bits |= ST_OUT_OF_RANGE;
    r1(c, resp, bits);
    if (bits)
        return EMMC_RSP_48;             /* no data, and the state stays / 데이터가 없고 상태도 유지된다. */
    c->xfer_csd = 0;
    c->xfer_single = !multi;
    c->xfer_drop = 0;
    c->xfer_wp = (uint8_t)protected(c, area);
    c->xfer_rel = write && multi && c->count_valid && c->count >> 31;
    if (c->xfer_rel && !(c->ext_csd[166] & 4u)) {
        violation(c, "eMMC: reliable write on a device without EN_REL_WR", block, count);
        c->xfer_rel = 0;
    }
    c->area = (uint8_t)area;
    c->next = block;
    c->left = !multi ? 1u : count != 0u ? count : OPEN_ENDED;
    c->state = write ? EMMC_RCV : EMMC_DATA;
    return EMMC_RSP_48;
}

/* CMD38 on the range of CMD35 and 36.
 * CMD35와 36으로 지정한 범위에 CMD38을 실행한다. */
static void erase(struct emmc_card *c, uint32_t mode)
{
    uint32_t area = c->ext_csd[179] & 7u, from = c->erase_from, to = c->erase_to, group = c->ext_csd[224] * 1024u, i, j;
    uint8_t fill[512];

    if (mode == 3u)
        return;                         /* discard: the old data may stay, and here they do
                                         * discard 후에는 이전 데이터가 남을 수 있다. 여기서는 그대로 남긴다. */
    if (mode == 0u && group != 0u) {    /* whole groups / 그룹 전체 단위 */
        from -= from % group;
        to += group - 1u - to % group;
    }
    memset(fill, c->ext_csd[181] & 1u ? 0xFF : 0, sizeof fill);
    for (i = c->ncached; area == 0u && i-- != 0u; )
        if (c->cached[i] >= from && c->cached[i] <= to)
            cache_forget(c, i);
    if (fill[0] != 0u) {
        for (i = from; i <= to && i < area_blocks(c, area); i++) {
            j = c->violations;
            emmc_card_poke(c, area, i, fill);
            if (j != c->violations)
                return;
        }
        return;
    }
    for (i = 0; i < c->nchunks; i++)
        for (j = 0; j < EMMC_CHUNK_BLOCKS; j++) {
            uint32_t block = (c->chunk[i] & 0x0FFFFFFFu) * EMMC_CHUNK_BLOCKS + j;

            if (c->chunk[i] >> 28 == area && block >= from && block <= to)
                emmc_card_poke(c, area, block, fill);
        }
}

static int do_erase(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4])
{
    uint32_t bits = 0, area = c->ext_csd[179] & 7u;

    if (c->state != EMMC_TRAN || area > 2u)
        return illegal(c);
    if (index == 35u) {
        c->erase_from = block_of(c, arg, &bits);
        judge(c, index, c->erase_from, 1, 0);           /* what it erases is judged with its end
                                                         * 실제로 지울 범위는 마지막 위치까지 보고 판정한다. */
        c->erase_step = bits == 0u;
    } else if (index == 36u) {
        c->erase_to = block_of(c, arg, &bits);
        if (c->erase_step != 1u) {
            bits |= ST_ERASE_SEQ;
            violation(c, "eMMC: CMD36 without CMD35", arg, 0);
        } else if (bits == 0u && c->erase_to < c->erase_from) {
            bits |= ST_ERASE_PARAM;
            violation(c, "eMMC: the end of an erase lies before its start", c->erase_from, c->erase_to);
        } else {
            judge(c, index, c->erase_from, c->erase_to - c->erase_from + 1u, 1);
        }
        c->erase_step = bits == 0u ? 2u : 0u;
    } else {
        if (c->erase_step != 2u) {
            bits |= ST_ERASE_SEQ;
            violation(c, "eMMC: CMD38 without a range", arg, 0);
        } else if (!(arg == 0u || (arg == 1u && (c->ext_csd[231] & 0x10u)) || (arg == 3u && c->ext_csd[192] >= 6u))) {
            bits |= ST_ERASE_PARAM;
        }
        c->erase_step = 0;
        r1(c, resp, bits);
        if (bits)
            return EMMC_RSP_48;
        if (protected(c, area))
            c->latched |= ST_WP_VIOLATION;
        else
            erase(c, arg);
        c->state = EMMC_PRG;
        begin_busy(c);
        return EMMC_RSP_48;
    }
    return r1(c, resp, bits);
}

static int execute(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4])
{
    int own = arg >> 16 == c->rca;

    if (c->state == EMMC_INA)
        return EMMC_RSP_NONE;
    switch (index) {
    case 0:
        if (arg != 0u)
            violation(c, "eMMC: CMD0 with an argument", arg, 0);
        reset(c, 1);
        return EMMC_RSP_NONE;
    case 1:
        if (c->state != EMMC_IDLE)
            return illegal(c);
        resp[0] = c->cfg.byte_addressed ? 0x00FF8080u : 0x40FF8080u;
        if (arg == 0u)                  /* a question for the voltages only / 전압만 묻는 요청 */
            return EMMC_RSP_48;
        if (c->cmd1_arg != 0u && c->cmd1_arg != arg)
            violation(c, "eMMC: CMD1 repeated with another argument", c->cmd1_arg, arg);
        c->cmd1_arg = arg;
        if (!c->cfg.byte_addressed && !(arg & 0x40000000u)) {
            c->state = EMMC_INA;        /* the host does not know sector addresses / 호스트가 섹터 주소를 지원하지 않는다. */
            return EMMC_RSP_NONE;
        }
        if (c->fault.cmd1_busy_polls != 0u) {
            if (c->fault.cmd1_busy_polls != 0xFFFFFFFFu)
                c->fault.cmd1_busy_polls--;
            return EMMC_RSP_48;
        }
        resp[0] |= 0x80000000u;
        c->state = EMMC_READY;
        return EMMC_RSP_48;
    case 2:
        if (c->state != EMMC_READY)
            return illegal(c);
        c->state = EMMC_IDENT;
        memcpy(resp, c->cid, sizeof c->cid);
        return EMMC_RSP_136;
    case 3:
        if (c->state != EMMC_IDENT || arg >> 16 == 0u)
            return illegal(c);
        r1(c, resp, 0);
        c->rca = (uint16_t)(arg >> 16);
        c->state = EMMC_STBY;
        return EMMC_RSP_48;
    case 5:
        if (!own)
            return EMMC_RSP_NONE;
        if (c->state != (arg & 0x8000u ? EMMC_STBY : EMMC_SLP))
            return illegal(c);
        r1(c, resp, 0);
        c->state = arg & 0x8000u ? EMMC_SLP : EMMC_STBY;
        begin_busy(c);
        return EMMC_RSP_48;
    case 6:
        return c->state == EMMC_TRAN ? do_switch(c, arg, resp) : illegal(c);
    case 7:
        return c->state >= EMMC_STBY && c->state <= EMMC_DIS ? do_select(c, arg, resp) : illegal(c);
    case 8:
        if (c->state != EMMC_TRAN)
            return illegal(c);
        r1(c, resp, 0);
        c->xfer_csd = 1;
        c->left = 1;
        c->state = EMMC_DATA;
        return EMMC_RSP_48;
    case 9:
    case 10:
        if (!own)
            return EMMC_RSP_NONE;
        if (c->state != EMMC_STBY)
            return illegal(c);
        memcpy(resp, index == 9u ? c->csd : c->cid, sizeof c->csd);
        return EMMC_RSP_136;
    case 12:                            /* the address is not looked at / 주소는 확인하지 않는다. */
        if (c->state != EMMC_DATA && c->state != EMMC_RCV)
            return illegal(c);
        r1(c, resp, 0);
        c->left = 0;
        if (c->state == EMMC_DATA) {
            c->state = EMMC_TRAN;
        } else {
            c->state = EMMC_PRG;
            begin_busy(c);
        }
        return EMMC_RSP_48;
    case 13:
        if (!own)
            return EMMC_RSP_NONE;
        if (c->state < EMMC_STBY || c->state > EMMC_BTST)
            return illegal(c);
        r1(c, resp, 0);
        if (c->state == EMMC_TRAN && c->fault.not_ready != 0u) {
            c->fault.not_ready--;
            resp[0] &= ~ST_READY;
        }
        return EMMC_RSP_48;
    case 16:
        return c->state == EMMC_TRAN ? r1(c, resp, arg == 512u ? 0u : ST_BLOCK_LEN) : illegal(c);
    case 17:
    case 18:
    case 24:
    case 25:
        return do_transfer(c, index, arg, resp);
    case 23:
        if (c->state != EMMC_TRAN)
            return illegal(c);
        c->count = arg;
        c->count_valid = 1;
        return r1(c, resp, 0);
    case 35:
    case 36:
    case 38:
        return do_erase(c, index, arg, resp);
    default:
        return illegal(c);
    }
}

int emmc_card_cmd(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4], int *crc_ok, uint64_t now_us)
{
    int rsp, spoilt, lost, paired;

    index &= 63u;
    memset(resp, 0, 4u * sizeof resp[0]);
    *crc_ok = 1;
    advance(c, now_us);
    note(c, index, arg);
    c->commands[index]++;
    if (c->hook != NULL)
        c->hook(c->hook_arg, c, index, arg);
    spoilt = hit(&c->fault.rsp_crc_cmd);
    lost = hit(&c->fault.silent_cmd);
    if (c->hz == 0u) {
        violation(c, "eMMC: command without a card clock", index, arg);
        return EMMC_RSP_NONE;
    }
    c->quiet_since = c->now;
    if (c->fresh && index <= 1u && c->powered && !c->fault.absent) {
        c->fresh = 0;
        if (c->now - c->clock_since < FIRST_US || within(c, c->clock_since, FIRST_CLOCKS))
            violation(c, "eMMC: the first command came within 1 ms or 74 clocks of the start of the clock", index, c->hz);
    }
    if (dead(c))
        return EMMC_RSP_NONE;

    /* What the host must not do, whether the device understands the command or not.
     * 장치가 명령을 이해하는지와 관계없이 호스트가 해서는 안 되는 동작 */
    if (index != 0u && c->hz > clock_limit(c))
        violation(c, "eMMC: the card clock is too fast", index, c->hz);
    if ((c->busy && index != 12u && index != 13u) || c->clock_moved) {
        if (index != 0u || !c->slow_set)
            violation(c, c->clock_moved ? "eMMC: the card clock was changed while the device was busy"
                                        : "eMMC: command while the device is busy", index, arg);
    }
    c->clock_moved = c->slow_set = 0;
    if (index == 4u || index == 15u || (index >= 26u && index <= 29u) || index == 42u || index == 56u || index >= 60u ||
        (index == 38u && arg != 0u && arg != 1u && arg != 3u))
        violation(c, "eMMC: a command that nobody may send", index, arg);
    paired = index == 18u || index == 25u;
    if (c->count_valid && c->count_told && !paired)
        violation(c, "eMMC: a command between CMD23 and its transfer", index, arg);

    if (lost) {
        c->count_valid = 0;
        if (c->state != EMMC_INA)
            c->latched |= ST_COM_CRC;
        return EMMC_RSP_NONE;
    }
    if (c->ext_csd[34] == 2u || c->ext_csd[34] == 3u || (c->ext_csd[34] == 4u && index != 5u && index != 7u))
        c->ext_csd[34] = 1;             /* any command takes the notification back; that the way to sleep does not is [A]
                                         * 어떤 명령이든 통지를 취소한다. 절전 상태에 들어가는 과정은 예외로 본다 [A]. */
    if (c->erase_step != 0u && index != 13u && index != 35u && index != 36u && index != 38u) {
        c->erase_step = 0;
        c->latched |= ST_ERASE_RESET;
    }
    if (!paired)
        c->count_valid = 0;
    rsp = execute(c, index, arg, resp);
    if (paired)
        c->count_valid = 0;
    if (index == 23u)
        c->count_told = rsp != EMMC_RSP_NONE && !spoilt && !(resp[0] & 0xFFFFE080u);
    *crc_ok = rsp == EMMC_RSP_NONE || (index != 1u && !spoilt);
    if (c->nlog <= EMMC_LOG_MAX)
        c->log[c->nlog - 1u].rsp = (uint8_t)rsp;
    return rsp;
}

/* ---- data ----
 * 데이터 */
int emmc_card_read_block(struct emmc_card *c, uint8_t out[512], uint64_t now_us)
{
    uint32_t i;
    int spoilt;

    advance(c, now_us);
    if (dead(c) || c->state != EMMC_DATA || c->left == 0u)
        return 0;
    if (c->hz == 0u) {
        violation(c, "eMMC: data without a card clock", c->next, 0);
        return 0;
    }
    c->quiet_since = c->now;
    if (c->xfer_csd) {
        memcpy(out, c->ext_csd, 512);
        for (i = 0; i < NCELLS; i++)
            if (cells[i].write_only)
                out[cells[i].index] = 0;
    } else {
        if (c->next >= area_blocks(c, c->area)) {
            c->latched |= ST_OUT_OF_RANGE;      /* it stops sending and waits for CMD12 / 전송을 멈추고 CMD12를 기다린다. */
            c->left = 0;
            return 0;
        }
        if (c->fault.lost_block == c->next + 1u) {
            c->latched |= ST_ECC_FAILED;
            c->left = 0;
            return 0;
        }
        emmc_card_peek(c, c->area, c->next++, out);
    }
    if (c->left != OPEN_ENDED && --c->left == 0u)
        c->state = EMMC_TRAN;
    spoilt = lines_spoil(c);
    if (hit(&c->fault.rd_crc_block) || spoilt) {
        out[0] ^= 0xFFu;
        return -1;
    }
    return 1;
}

int emmc_card_write_block(struct emmc_card *c, const uint8_t in[512], uint64_t now_us)
{
    uint8_t garbage[512];
    int spoilt;

    advance(c, now_us);
    if (dead(c) || c->state != EMMC_RCV || c->left == 0u || c->xfer_drop)
        return 0;
    if (c->hz == 0u) {
        violation(c, "eMMC: data without a card clock", c->next, 0);
        return 0;
    }
    c->quiet_since = c->now;
    if (c->busy)
        violation(c, "eMMC: a block while the device is busy", c->next, c->left);
    if (hit(&c->fault.power_cut_block)) {
        if (!c->xfer_rel && !cache_takes(c) && !c->xfer_wp && c->next < area_blocks(c, c->area)) {
            memset(garbage, 0xA5, sizeof garbage);
            store(c, garbage);          /* the block in flight; a reliable write leaves the old one
                                         * 전송 중인 블록이다. 신뢰성 쓰기는 기존 블록을 유지한다. */
        }
        cache_lose(c);
        c->powered = 0;
        c->busy = c->stuck = 0;
        return 0;
    }
    spoilt = lines_spoil(c);
    if (hit(&c->fault.wr_crc_block) || spoilt) {
        c->xfer_drop = 1;
        if (c->xfer_single)
            c->state = EMMC_TRAN;       /* the transfer has ended; otherwise it waits for CMD12 [A]
                                         * 전송이 끝났다. 그 외에는 CMD12를 기다린다 [A]. */
        return c->fault.broken_line_mask & 1u ? 0 : 5;                  /* the status comes on DAT0 / 상태는 DAT0으로 전달된다. */
    }
    if (c->xfer_wp)
        c->latched |= ST_WP_VIOLATION;
    else if (c->next >= area_blocks(c, c->area))
        c->latched |= ST_OUT_OF_RANGE;
    else {
        store(c, in);
        if (c->fault.lost_block == c->next + 1u)
            c->fault.lost_block = 0;
    }
    c->next++;
    if (c->left != OPEN_ENDED && --c->left == 0u)
        c->state = EMMC_PRG;
    begin_busy(c);
    return 2;
}

/* ---- the rest of the bus ----
 * 그 밖의 버스 처리 */
int emmc_card_dat0_low(struct emmc_card *c, uint64_t now_us)
{
    advance(c, now_us);
    return !dead(c) && c->busy;
}

void emmc_card_bus(struct emmc_card *c, uint32_t hz, uint8_t width, uint8_t hs)
{
    advance(c, c->env != NULL ? c->env->now_us(c->env->host) : c->now);
    if (hz != c->hz) {
        c->clock_moved |= c->busy;      /* judged at the next command / 다음 명령에서 판정한다. */
        if (!c->busy && c->powered && !c->fault.absent && within(c, c->quiet_since, LAST_CLOCKS) && c->hz != 0u)
            violation(c, "eMMC: the card clock was stopped or changed within 8 clocks of a transaction", c->hz, hz);
        c->clock_since = c->now;
    }
    c->slow_set = hz != 0u && hz <= IDENT_HZ;
    c->hz = hz;
    c->width = width;
    c->hs = hs;
    note(c, EMMC_EV_BUS, 0);
}

void emmc_card_rst_n(struct emmc_card *c, uint64_t now_us)
{
    advance(c, now_us);
    note(c, EMMC_EV_RST_N, 0);
    if (c->fault.absent || !c->powered || c->fault.ignore_rst_n || (c->ext_csd[162] & 3u) != 1u)
        return;
    reset(c, 0);
    c->clock_moved = 0;
}

void emmc_card_power_cycle(struct emmc_card *c, uint64_t now_us)
{
    advance(c, now_us);
    note(c, EMMC_EV_POWER, 0);
    reset(c, 0);
    c->clock_moved = 0;
    c->fresh = 1;
    c->powered = 1;
    c->on_known = 1;
    c->on_since = c->now;
}

/* ---- set-up ----
 * 설정 */
void emmc_card_log_clear(struct emmc_card *c)
{
    c->nlog = 0;
    c->before.hz = c->hz;
    c->before.width = c->width;
    c->before.hs = c->hs;
    memset(c->commands, 0, sizeof c->commands);
}

uint8_t *emmc_card_ext_csd(struct emmc_card *c) { return c->ext_csd; }
uint32_t *emmc_card_csd(struct emmc_card *c) { return c->csd; }
uint32_t *emmc_card_cid(struct emmc_card *c) { return c->cid; }
uint32_t emmc_card_violations(const struct emmc_card *c) { return c->violations; }

void emmc_card_init(struct emmc_card *c, const struct emmc_card_cfg *cfg)
{
    uint8_t *e = c->ext_csd;
    uint32_t i, size = cfg->sec_count, c_size = 0xFFFu, read_bl = 9;

    memset(c, 0, sizeof *c);
    c->cfg = *cfg;
    c->fault.busy_us = 300;
    c->fault.rsp_crc_cmd = c->fault.silent_cmd = c->fault.rd_crc_block = c->fault.wr_crc_block = -1;
    c->fault.power_cut_block = c->fault.range_err_cmd = -1;
    c->powered = c->fresh = 1;
    c->width = 1;
    c->rca = 1;

    /* An invented part. The low byte of CID and CSD holds the CRC and is no business of a driver.
     * 가상의 부품이다. CID와 CSD의 하위 바이트에는 CRC가 들어 있으며 드라이버가 관여할 부분이 아니다. */
    c->cid[3] = 0x11014B4Bu;            /* manufacturer 0x11, BGA, OEM 'K', name "KWSIM1"
                                         * 제조사 0x11, BGA, OEM 'K', 이름 "KWSIM1" */
    c->cid[2] = 0x5753494Du;
    c->cid[1] = 0x31100001u;            /* revision 1.0, serial number / 리비전 1.0과 일련번호 */
    c->cid[0] = 0x234567A5u;
    if (cfg->byte_addressed) {          /* C_SIZE x 512 x READ_BL_LEN: whole MiB up to 2 GiB
                                         * C_SIZE × 512 × READ_BL_LEN은 MiB의 정수배이며 최대 2 GiB다. */
        read_bl = 10;
        c_size = size / 1024u - 1u;
    }
    c->csd[3] = 3u << 30 | 4u << 26 | 0x4Fu << 16 | 1u << 8 | 0x32u;    /* structure 3, SPEC_VERS 4, TAAC, NSAC, 26 MHz
         * 구조 3, SPEC_VERS 4, TAAC, NSAC, 26 MHz */
    c->csd[2] = 0x0F5u << 20 | read_bl << 16 | c_size >> 2;
    c->csd[1] = (c_size & 3u) << 30 | 7u << 15;                         /* C_SIZE_MULT 7 / C_SIZE_MULT 값은 7이다. */
    c->csd[0] = 2u << 26 | 9u << 22 | 0xA5u;                            /* R2W_FACTOR, WRITE_BL_LEN
         * R2W_FACTOR와 WRITE_BL_LEN 필드 */

    for (i = 0; i < 4u; i++)
        e[212u + i] = (uint8_t)(size >> 8u * i);
    e[61] = e[63] = cfg->native_4k;
    e[160] = 7;
    e[162] = cfg->rst_n_function;
    e[168] = 1;
    e[192] = cfg->rev;
    e[194] = 2;
    e[196] = cfg->device_type;
    e[199] = 0x0A;                      /* partition switch 100 ms / 파티션 전환에 100 ms */
    e[217] = 0x10;
    e[222] = 1;
    e[223] = e[224] = 1;
    e[226] = cfg->boot_mult;
    e[228] = cfg->boot_mult != 0u ? 7 : 0;
    e[231] = 0x15;
    e[232] = 1;
    e[241] = 0x0A;
    e[502] = e[503] = e[504] = 1;
    if (cfg->rev >= 6u) {
        e[166] = 0x15;                  /* EN_REL_WR / EN_REL_WR 신뢰성 쓰기 활성화 */
        e[167] = 0x1F;
        e[231] = 0x55;
        e[247] = 0x0A;
        e[248] = 0x0A;                  /* generic CMD6 100 ms / 일반 CMD6에 100 ms */
        if (cfg->has_cache)
            e[250] = EMMC_CACHE_BLOCKS * 512u * 8u / 1024u >> 8;        /* 256 kbit / 용량은 256 kbit */
    }
    if (cfg->rev >= 7u)
        e[216] = 0x0A;
}

void emmc_card_fixture(struct emmc_card *c, char part, uint8_t *pool, uint32_t pool_chunks)
{
    struct emmc_card_cfg cfg = {
        .sec_count = 30535680u, .pool = pool, .pool_chunks = pool_chunks, .boot_mult = 4, .rev = 8, .device_type = 0x57,
    };

    if (part == 'B') {
        cfg.sec_count = 2097152u;
        cfg.byte_addressed = 1;
        cfg.boot_mult = 0;
        cfg.rev = 5;
        cfg.device_type = 0x01;
    }
    emmc_card_init(c, &cfg);
    if (part == 'C') {
        c->ext_csd[202] = 0x10;
        c->ext_csd[200] = 0x03;
        c->ext_csd[203] = 0x21;
        c->ext_csd[201] = 0x12;
    }
}

void emmc_card_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct emmc_card_model *m = model;
    char part = cfg != NULL && cfg->param[0] != 0u ? (char)cfg->param[0] : 'A';

    emmc_card_fixture(&m->card, part, m->pool, sizeof m->pool / EMMC_CHUNK_BYTES);
    m->card.env = env;
}

const struct kw_sim_model_desc emmc_card_model_desc = {
    "emmc_card", sizeof(struct emmc_card_model), NULL, emmc_card_model_init
};
