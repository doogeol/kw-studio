/* eMMC subsystem: identification and mode selection of the device behind a host, transfers with their recovery, boot areas,
 * suspend and hand-over.
 *
 * The host sends single commands and never waits for the device: every sequence, every wait and every repeat is here and runs
 * under the lock of the host. What the lock protects between two calls stands in kw_emmc_priv.h.
 * eMMC 하위 시스템은 호스트에 연결된 장치의 식별과 모드 선택, 전송과 복구, 부팅 영역, 일시 중지와 인계를 담당한다. 호스트는
 * 명령 하나씩만 보내며 장치를 기다리지 않는다. 모든 명령 순서와 대기, 반복은 여기서 호스트 잠금을 잡고 처리한다. 두 호출
 * 사이에 잠금으로 보호하는 내용은 kw_emmc_priv.h에 있다. */
#include <stddef.h>
#include <string.h>
#include <kw/kw_export.h>
#include "kw_emmc_priv.h"

/* What CMD9 tells. Never kept: the clock of the data transfer mode is not the one of the identification.
 * CMD9에서 얻는 정보다. 데이터 전송 모드와 식별 모드의 클럭이 달라 보관하지 않는다. */
struct emmc_id {
    uint32_t legacy_hz;                 /* highest clock without high-speed timing / 고속 타이밍을 쓰지 않을 때의 최대 클럭 */
    uint16_t csd_units, csd_shift;      /* capacity of a device of at most 2 GiB: C_SIZE + 1 units of 2^shift blocks; 0 units: the
                                         * CSD has blocks of less than 512 bytes, as no eMMC does
                                         * 2 GiB 이하 장치의 용량은 2^shift 블록을 한 단위로 C_SIZE + 1단위다. 0단위는 CSD의
                                         * 블록이 512바이트보다 작다는 뜻이며 그런 eMMC는 없다. */
};

static int emmc_reinit(const struct kw_device *dev);

static uint32_t min_u32(uint32_t a, uint32_t b) { return a < b ? a : b; }
static uint32_t max_u32(uint32_t a, uint32_t b) { return a > b ? a : b; }

/* ---- commands and waits ------------------------------------------------------------------------------------------------
 * 명령과 대기 */

int kw_emmc_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t flags, uint32_t *resp)
{
    struct kw_mmc_req req = { .arg = arg, .opcode = (uint8_t)opcode, .flags = (uint8_t)flags };
    int r = kw_mmc_owner_request(dev, &req);

    if (resp != NULL)
        *resp = req.resp[0];
    return r;
}

__attribute__((always_inline))                          /* a frame of its own would lie below every transfer
                                                         * 이 스택 프레임이 따로 있으면 모든 전송보다 아래에 놓인다 */
static inline int emmc_status(const struct kw_device *dev, uint32_t *st)
{
    return kw_emmc_cmd(dev, EMMC_SEND_STATUS, EMMC_RCA_ARG, KW_MMC_RSP_R1, st);
}

int kw_emmc_status_error(uint32_t st)
{
    if (st & ST_WRITE_PROTECT)
        return KW_EPERM;
    if (st & ST_ADDRESS)
        return KW_EINVAL;
    return st & ST_ERRORS ? KW_EIO : KW_OK;
}

static int is_idle(uint32_t st) { return ST_STATE(st) == ST_TRAN && (st & ST_READY) != 0u; }

int kw_emmc_check(const struct kw_device *dev)
{
    uint32_t st;
    int r = emmc_status(dev, &st);

    if (r != KW_OK)
        return r;
    return is_idle(st) ? kw_emmc_status_error(st) : KW_EIO;     /* no error of its own stands for "still in a transfer"
                                                                 * 아직 전송 중임을 나타내는 별도 오류가 없다 */
}

/* Has the limit passed? The tick decides, because a sleep may last two ticks longer than asked: counted sleeps would make
 * every limit twice as long at 1 kHz.
 * 제한 시간을 넘겼는지는 tick으로 판단한다. 수면 시간이 요청보다 두 tick 더 길어질 수 있어 수면 횟수로 세면 1 kHz에서 모든
 * 제한 시간이 두 배가 된다. */
static int emmc_over(uint32_t start, uint32_t limit_ms)
{
    return (uint32_t)kw_tick_get() - start > limit_ms * (uint32_t)KW_CFG_TICK_HZ / 1000u + 1u;
}

int kw_emmc_wait_busy(const struct kw_device *dev, uint32_t limit_ms)
{
    uint32_t start = (uint32_t)kw_tick_get(), looks;

    for (looks = 0; ; looks++) {
        int over = emmc_over(start, limit_ms);

        if (!kw_mmc_owner_busy(dev))
            return KW_OK;
        if (over)                       /* asked before the look, so a thread that did not run is no slow device
                                         * 상태를 보기 전에 시간을 확인한다. 그래야 스레드가 실행되지 못한 것을 장치가 느린
                                         * 것으로 오인하지 않는다. */
            return KW_ETIMEOUT;
        if (looks < 20u)
            kw_drv_udelay(100u);        /* most phases are short: a sleep would cost up to two ticks
                                         * 대부분의 단계는 짧다. 잠들면 최대 두 tick이 든다. */
        else
            kw_drv_sleep(1000u);
    }
}

int kw_emmc_recover(const struct kw_device *dev)
{
    uint32_t st, i;

    for (i = 0; i < 3u; i++) {
        if (emmc_status(dev, &st) != KW_OK)     /* what the device had latched is told once and dropped here
                                                 * 장치에 래치된 내용은 한 번만 알리고 여기서 버린다 */
            continue;
        if (ST_STATE(st) == ST_DATA || ST_STATE(st) == ST_RCV)      /* CMD12 is illegal in every other state
             * 다른 모든 상태에서 CMD12는 허용되지 않는다 */
            (void)kw_emmc_cmd(dev, EMMC_STOP, 0, KW_MMC_RSP_R1B, NULL);
        if (kw_emmc_wait_busy(dev, EMMC_BUSY_MAX_MS) != KW_OK)
            return KW_ETIMEOUT;                 /* only a reset helps / 리셋만이 해결책이다 */
        if (emmc_status(dev, &st) == KW_OK && is_idle(st))
            return KW_OK;
    }
    return KW_EIO;
}

void kw_emmc_settle(const struct kw_device *dev)
{
    if (kw_emmc_recover(dev) != KW_OK)
        emmc_card(dev)->state = KW_EMMC_ST_STALE;
}

/* New bus conditions. The device needs 8 more clocks behind a command or a block, and a change may stop the clock.
 * 버스 조건을 변경한다. 장치는 명령이나 블록 뒤에 클럭 8개가 더 필요한데 변경 도중 클럭이 멈출 수 있다. */
static int emmc_set_ios(const struct kw_device *dev, const struct kw_mmc_ios *ios)
{
    kw_drv_udelay(100u);
    return kw_mmc_owner_set_ios(dev, ios);
}

/* ---- CMD6 --------------------------------------------------------------------------------------------------------------
 * CMD6 처리 */

/* One CMD6 with its busy phase. No status is asked: after a change of the bus that is only possible on the new settings, and
 * after a power-off notification every command would take it back.
 * CMD6 하나와 이어지는 busy 구간을 처리한다. 상태는 묻지 않는다. 버스를 바꾼 뒤에는 새 설정에서만 상태를 물을 수 있고 전원
 * 끄기 알림 뒤에는 어떤 명령이든 알림을 취소하기 때문이다. */
static int emmc_sw(const struct kw_device *dev, uint32_t arg, uint32_t limit_ms)
{
    int r = kw_emmc_cmd(dev, EMMC_SWITCH, arg, KW_MMC_RSP_R1B, NULL);

    return r == KW_OK ? kw_emmc_wait_busy(dev, limit_ms) : r;
}

/* Access mode 3: writes the byte.
 * 접근 모드 3은 바이트를 쓴다. */
static int emmc_switch_start(const struct kw_device *dev, uint32_t index, uint32_t value, uint32_t limit_ms)
{
    return emmc_sw(dev, 0x03000000u | index << 16 | value << 8, limit_ms);
}

static int emmc_switch(const struct kw_device *dev, uint32_t index, uint32_t value, uint32_t limit_ms)
{
    int r = emmc_switch_start(dev, index, value, limit_ms);

    return r == KW_OK ? kw_emmc_check(dev) : r;         /* SWITCH_ERROR is one of the error bits
                                                         * SWITCH_ERROR도 오류 비트 중 하나다 */
}

/* Bits 2:0 of PARTITION_CONFIG select the area. The others, the boot source, are not volatile and may wear out: so the bits
 * are set and cleared one by one (access modes 1 and 2), and the byte is never written as a whole. The area is 0 before.
 * PARTITION_CONFIG의 비트 2:0이 영역을 선택한다. 나머지 부팅 소스 비트는 비휘발성이라 마모될 수 있다. 따라서 접근 모드 1과 2로
 * 비트를 하나씩 설정하거나 지우며 바이트 전체를 쓰지 않는다. 변경 전의 영역은 0이다. */
static inline __attribute__((always_inline))            /* a frame of its own would lie on the deepest path of a read
                                                         * 별도 스택 프레임을 쓰면 읽기의 가장 깊은 호출 경로에 놓인다 */
int emmc_area_switch(const struct kw_device *dev, uint32_t area, uint32_t arg)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    c->area = EMMC_AREA_UNSURE;                         /* until the device has said that it is done
                                                         * 장치가 완료를 알릴 때까지 */
    r = emmc_sw(dev, EXT_PARTITION << 16 | arg, c->part_ms);
    if (r == KW_OK)
        r = kw_emmc_check(dev);
    if (r == KW_OK)
        c->area = (uint8_t)area;
    return r;
}

static int emmc_area_set(const struct kw_device *dev, uint32_t area) { return emmc_area_switch(dev, area, 0x01000000u | area << 8); }
static int emmc_area_clear(const struct kw_device *dev) { return emmc_area_switch(dev, KW_EMMC_AREA_USER, 0x02000000u | 7u << 8); }

int kw_emmc_area_begin(const struct kw_device *dev, uint32_t area)
{
    uint32_t i;
    int r;

    for (i = 0; ; i++) {
        r = emmc_area_set(dev, area);
        if (r == KW_OK)
            return KW_OK;
        emmc_card(dev)->state = KW_EMMC_ST_STALE;       /* which area is selected is not known: CMD0 selects the user area
                                                         * 선택된 영역을 알 수 없다. CMD0으로 사용자 영역을 선택한다. */
        if (emmc_reinit(dev) != KW_OK || i != 0u)
            return r;
    }
}

int kw_emmc_area_end(const struct kw_device *dev, int r)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int end = KW_EIO;

    if (c->state == KW_EMMC_ST_READY)
        end = emmc_area_clear(dev);
    if (end != KW_OK) {
        c->state = KW_EMMC_ST_STALE;
        end = emmc_reinit(dev);
    }
    return r != KW_OK ? r : end;                        /* the transfer itself was good if r is KW_OK
                                                         * r이 KW_OK이면 전송 자체는 성공했다 */
}

/* ---- identification ----------------------------------------------------------------------------------------------------
 * 장치 식별 */

/* CMD0, then CMD1 until the device is ready. A device answers CMD1 in its idle state only, so CMD0 is sent again until there
 * is an answer: a single one can get lost. *ocr: the answer. KW_ENODEV: there was none at all.
 * CMD0을 보내고 장치가 준비될 때까지 CMD1을 보낸다. 장치는 유휴 상태에서만 CMD1에 응답하고 CMD0 한 번은 유실될 수 있으므로
 * 응답이 올 때까지 CMD0도 다시 보낸다. *ocr에 응답을 담는다. 응답이 한 번도 없으면 KW_ENODEV다. */
static int emmc_wake(const struct kw_device *dev, uint32_t *ocr)
{
    uint32_t start = (uint32_t)kw_tick_get();
    int over, seen = 0, r;

    for (;;) {
        struct kw_mmc_req q = { .arg = EMMC_OCR_ARG, .opcode = EMMC_SEND_OP_COND, .flags = KW_MMC_RSP_R3 };

        over = emmc_over(start, seen ? EMMC_READY_MS : EMMC_RAMP_MS);
        if (!seen) {
            r = kw_emmc_cmd(dev, EMMC_GO_IDLE, 0, KW_MMC_RSP_NONE | KW_MMC_F_INIT, NULL);
            if (r != KW_OK)
                return r;
            kw_drv_udelay(100u);                        /* at least 8 clocks / 최소 8클럭 */
        }
        r = kw_mmc_owner_request(dev, &q);
        if (r == KW_OK) {
            *ocr = q.resp[0];
            if (q.resp[0] & 0x80000000u)
                return KW_OK;
            if (!seen)
                over = 0;                               /* it has just come: the longer limit holds from now on
                                                         * 방금 도착했다. 이제부터 더 긴 제한 시간을 적용한다. */
            seen = 1;
        } else if (seen || q.err != KW_MMC_ERR_RSP_TIMEOUT) {
            return r;                                   /* a fault of the controller, or a device that fell silent
                                                         * 컨트롤러 결함 또는 응답을 멈춘 장치 */
        }
        if (over)
            return seen ? KW_ETIMEOUT : KW_ENODEV;
        kw_drv_sleep(10000u);
    }
}

/* CMD2 and CMD9.
 * CMD2와 CMD9다. */
__attribute__((noinline))                               /* its request would lie below every other command of the caller
                                                         * 이 요청이 호출자의 다른 모든 명령 아래 스택에 놓이게 된다 */
static int emmc_long_cmd(const struct kw_device *dev, uint32_t opcode, uint32_t arg, uint32_t reg[4])
{
    struct kw_mmc_req q = { .arg = arg, .opcode = (uint8_t)opcode, .flags = KW_MMC_RSP_R2 };
    int r = kw_mmc_owner_request(dev, &q);

    memcpy(reg, q.resp, sizeof q.resp);
    return r;
}

/* From any state of the device to the transfer state: 1 line, legacy timing, nothing written, no data phase. The card state is
 * NONE: the facts of the device are stored. STALE: it must be the same device.
 * 장치의 현재 상태와 무관하게 전송 상태로 옮긴다. 한 라인과 기존 타이밍을 쓰며 아무것도 기록하지 않고 데이터 단계도 없다. 카드
 * 상태가 NONE이면 장치 정보를 저장한다. STALE이면 같은 장치여야 한다. */
static int emmc_identify(const struct kw_device *dev, struct emmc_id *id)
{
    struct kw_mmc_host *h = dev->data;
    struct kw_emmc_card *c = &h->card;
    struct kw_mmc_ios ios = { .clock_hz = 400000u, .bus_width = 1, .timing = KW_MMC_TIMING_LEGACY, .power = KW_MMC_POWER_ON };
    uint32_t reg[4], ocr, sector, bl;
    int r;

    /* A healthy device may still be busy, with a CMD6 whose response was lost. Its clock must not change before it is ready.
     * One that is stuck gets RST_n, which it obeys if it was configured so, and the clock changes all the same: CMD0 is the
     * next command then, the one that it has to accept.
     * 정상 장치도 응답이 유실된 CMD6를 아직 처리 중일 수 있다. 준비되기 전에 클럭을 바꾸면 안 된다. 멈춘 장치에는 RST_n을
     * 보낸다. 그렇게 설정된 경우에만 리셋에 응하지만 클럭은 어느 쪽이든 바꾼다. 다음 명령은 장치가 반드시 받아들여야 하는
     * CMD0이기 때문이다. */
    if (h->actual_hz != 0u)
        (void)kw_emmc_wait_busy(dev, c->cmd6_ms != 0u ? max_u32(c->cmd6_ms, c->part_ms) : EMMC_CMD6_MS);
    if (h->caps & KW_MMC_CAP_HW_RESET)
        (void)kw_mmc_owner_hw_reset(dev);
    r = emmc_set_ios(dev, &ios);
    if (r != KW_OK)
        return r;
    kw_drv_sleep(1000u);                                /* 1 ms and 74 clocks from a stable supply
                                                         * 전원이 안정된 뒤 1 ms와 74클럭 */
    r = emmc_wake(dev, &ocr);
    if (r != KW_OK)
        return r;
    c->area = KW_EMMC_AREA_USER;                        /* CMD0 / CMD0 명령 */

    r = emmc_long_cmd(dev, EMMC_ALL_SEND_CID, 0, reg);
    if (r != KW_OK)
        return r;
    reg[0] &= 0xFFFFFF00u;                              /* CRC7 and end bit: not defined by the host
                                                         * CRC7과 끝 비트는 호스트가 정의하지 않는다 */
    sector = ocr & 0x40000000u ? KW_EMMC_F_SECTOR : 0u; /* never concluded from the size / 크기만으로 판단하지 않는다 */
    if (c->state == KW_EMMC_ST_NONE) {
        memcpy(c->cid, reg, sizeof c->cid);
        c->flags = (uint8_t)sector;
        c->shift = sector != 0u ? 0u : EMMC_BLOCK_SHIFT;
    } else if (memcmp(c->cid, reg, sizeof c->cid) != 0 || (c->flags & KW_EMMC_F_SECTOR) != sector) {
        return KW_EIO;                                  /* another device: what is known of the size would be wrong
                                                         * 다른 장치라면 기존에 파악한 크기가 틀리게 된다 */
    }
    r = kw_emmc_cmd(dev, EMMC_SET_RCA, EMMC_RCA_ARG, KW_MMC_RSP_R1, NULL);
    if (r == KW_OK)
        r = emmc_long_cmd(dev, EMMC_SEND_CSD, EMMC_RCA_ARG, reg);
    if (r != KW_OK)
        return r;
    if (((reg[3] >> 26) & 15u) < 4u)                    /* SPEC_VERS: before 4.0 there is no EXT_CSD
                                                         * SPEC_VERS가 4.0 미만이면 EXT_CSD가 없다 */
        return KW_ENOTSUP;
    id->legacy_hz = (reg[3] & 0xFFu) == 0x32u ? 26000000u : 20000000u;          /* TRAN_SPEED / TRAN_SPEED 값 */
    bl = (reg[2] >> 16) & 15u;                          /* READ_BL_LEN; then (C_SIZE + 1) x 4 x 2^C_SIZE_MULT blocks of it
                                                         * READ_BL_LEN에 이어 이 크기 블록이 (C_SIZE + 1) x 4 x
                                                         * 2^C_SIZE_MULT개다 */
    id->csd_units = (uint16_t)(bl < 9u ? 0u : ((reg[2] & 0x3FFu) << 2 | reg[1] >> 30) + 1u);
    id->csd_shift = (uint16_t)(((reg[1] >> 15) & 7u) + bl - 7u);

    ios.clock_hz = min_u32(h->f_max, id->legacy_hz);
    r = emmc_set_ios(dev, &ios);
    if (r == KW_OK)
        r = kw_emmc_cmd(dev, EMMC_SELECT, EMMC_RCA_ARG, KW_MMC_RSP_R1, NULL);
    return r == KW_OK ? kw_emmc_check(dev) : r;
}

int kw_emmc_read_ext_csd(const struct kw_device *dev, void *buf)
{
    struct kw_mmc_req q = { .buf = buf, .blocks = 1, .timeout_ms = 1000, .opcode = EMMC_SEND_EXT_CSD,
                            .flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ };
    int r = kw_mmc_owner_request(dev, &q);

    return r == KW_OK ? kw_emmc_status_error(q.resp[0]) : r;
}

/* The blocks of the user area, from what EXT_CSD states and what the CSD states. Writes size_doubt: do they fit together?
 *
 * By the standard a device above 2 GiB has sector addresses, its size in SEC_COUNT and 0xFFF in C_SIZE; a smaller one has byte
 * addresses and its size in C_SIZE. Devices do not all keep to that: there are small ones with sector addresses and the
 * size in SEC_COUNT only (known from U-Boot). So nothing of this refuses a device. Where both registers state a size, the
 * smaller one holds.
 * EXT_CSD와 CSD에서 사용자 영역의 블록 수를 구하고 두 값이 일치하는지 size_doubt에 기록한다. 표준에 따르면 2 GiB 초과 장치는
 * 섹터 주소를 쓰고 크기는 SEC_COUNT에, 0xFFF는 C_SIZE에 넣는다. 더 작은 장치는 바이트 주소를 쓰고 크기를 C_SIZE에 넣는다. 모든
 * 장치가 이를 지키지는 않는다. 작은 장치도 섹터 주소를 쓰고 크기를 SEC_COUNT에만 넣는 사례가 U-Boot에서 알려져 있다. 따라서 이
 * 정보로 장치를 거부하지 않는다. 두 레지스터 모두 크기를 제공하면 작은 쪽을 쓴다. */
__attribute__((noinline))                               /* the caller has a large frame already
                                                         * 호출자가 이미 큰 스택 프레임을 사용한다 */
static uint32_t emmc_size(struct kw_emmc_card *c, uint32_t stated, const struct emmc_id *id)
{
    uint32_t unit, csd;

    if (c->flags & KW_EMMC_F_SECTOR) {
        c->size_doubt = stated <= 0x400000u || id->csd_units != 4096u;
        return stated;
    }
    c->size_doubt = 0;
    if (id->csd_units == 0u)
        return stated;
    unit = 1u << id->csd_shift;
    csd = (uint32_t)id->csd_units << id->csd_shift;     /* at most 2^12 units of 2^15 / 2^15 크기의 단위가 최대 2^12개 */
    if (stated == 0u)
        return csd;
    c->size_doubt = stated - csd + unit - 1u >= 2u * unit - 1u;        /* a unit apart, or more / 차이가 한 단위 이상이다 */
    return c->size_doubt ? min_u32(stated, csd) : stated;
}

/* Reads EXT_CSD and decides the modes; for attach only. The one function with a buffer of 512 bytes, so it must not become a
 * part of its caller.
 * verify: the second time, on the final width of the bus, which the device cannot tell: so the bytes are compared. The sealed
 * limits are made of this reading, the plain ones of the first.
 * EXT_CSD를 읽어 모드를 정한다. 연결할 때만 사용한다. 512바이트 버퍼를 쓰는 유일한 함수이므로 호출자 안에 인라인으로 넣으면 안
 * 된다. verify는 최종 버스 폭으로 두 번째 읽는 경우다. 장치가 버스 폭을 알려 주지 못하므로 바이트를 비교한다. 보호된 한도는
 * 이번 읽기로 만들고 일반 한도는 첫 번째 읽기로 만든다. */
__attribute__((noinline))
static int emmc_ext_csd(const struct kw_device *dev, const struct emmc_id *id, int verify)
{
    struct kw_mmc_host *h = dev->data;
    struct kw_emmc_card *c = &h->card;
    uint8_t e[512];
    uint32_t sec, size, boot, row, shift, hs_hz;
    int r = kw_emmc_read_ext_csd(dev, e);

    if (r != KW_OK)
        return r;
    sec = e[EXT_SEC_COUNT] | (uint32_t)e[EXT_SEC_COUNT + 1u] << 8 | (uint32_t)e[EXT_SEC_COUNT + 2u] << 16 |
          (uint32_t)e[EXT_SEC_COUNT + 3u] << 24;
    size = emmc_size(c, sec, id);
    boot = e[EXT_REV] >= 3u ? e[EXT_BOOT_MULT] * 256u : 0u;                     /* units of 128 KiB / 128 KiB 단위 */
    if (sec == 0u)
        sec = size;                                     /* a device of at most 2 GiB may state its size in the CSD only
                                                         * 2 GiB 이하 장치는 CSD에만 크기를 표시할 수 있다 */
    if (!(c->flags & KW_EMMC_F_SECTOR) && sec > EMMC_BYTE_BLOCKS)
        return KW_ENOTSUP;                              /* CMD arguments cannot address the last block
                                                         * CMD 인자로 마지막 블록을 지정할 수 없다 */
    if (!KW_GUARD_CHECK(EMMC_L1, sec <= size))
        sec = size;
    if (verify) {
        kw_seal_set(&c->top_user, size);
        kw_seal_set(&c->top_boot, boot);
#if KW_CFG_EMMC_BOOT_WP
        if (boot != 0u && ((e[EXT_BOOT_WP] & 0x80u) != 0u || (e[EXT_BOOT_WP] & 0x05u) == 0u))
            return KW_ENOTSUP;                          /* neither until power-off nor for good, or only one of the areas
                                                         * 전원을 끌 때까지의 보호와 영구 보호가 둘 다 없거나 한 영역만
                                                         * 보호된다 */
#endif
        return KW_GUARD_CHECK(EMMC_READ2, e[EXT_REV] == c->rev && e[EXT_DEVICE_TYPE] == c->device_type && sec == c->sec_count &&
                              boot == c->boot_blocks && (e[EXT_PARTITION] & 0xF8u) == c->part_cfg) ? KW_OK : KW_EIO;
    }
    if (sec == 0u || e[EXT_DATA_SECTOR] == 1u)          /* no size, or no blocks of 512 bytes
                                                         * 크기가 없거나 512바이트 블록이 없다 */
        return KW_ENOTSUP;

    c->sec_count = sec;
    c->rev = e[EXT_REV];
    c->device_type = e[EXT_DEVICE_TYPE];
    c->part_cfg = e[EXT_PARTITION] & 0xF8u;
    c->boot_blocks = boot;
    c->cmd6_ms = (uint16_t)max_u32(c->rev >= 6u ? e[EXT_CMD6_TIME] * 10u : 0u, EMMC_CMD6_MIN_MS);
    c->part_ms = (uint16_t)max_u32(e[EXT_PART_SWITCH] * 10u, EMMC_CMD6_MIN_MS);
    c->trim_mult = e[EXT_TRIM_MULT];
    c->sleep_exp = (uint8_t)min_u32(e[EXT_SLEEP_NOTIFY], 23u);
    if (e[EXT_SEC_FEATURE] & 0x10u)
        c->flags |= KW_EMMC_F_TRIM;
    if (e[EXT_RST_N] == 1u)
        c->flags |= KW_EMMC_F_RST_N;
    if (e[EXT_WR_REL_PARAM] & 0x04u)
        c->flags |= KW_EMMC_F_REL_WR;
    if (c->rev >= 6u) {
        c->flags |= KW_EMMC_F_DISCARD;
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
        c->flags |= KW_EMMC_F_NOTIFY;                   /* this one and the next: emmc_features() switches it on
                                                         * 이 기능과 다음 기능은 emmc_features()가 켠다 */
#endif
#if KW_CFG_EMMC_CACHE
        if (e[EXT_CACHE_SIZE] | e[EXT_CACHE_SIZE + 1u] | e[EXT_CACHE_SIZE + 2u] | e[EXT_CACHE_SIZE + 3u])
            c->flags |= KW_EMMC_F_CACHE;
#endif
    }

    if ((h->caps & KW_MMC_CAP_HS) && (c->device_type & 3u)) {
        c->timing = KW_MMC_TIMING_HS;
        hs_hz = c->device_type & 2u ? 52000000u : 26000000u;
    } else {
        c->timing = KW_MMC_TIMING_LEGACY;
        hs_hz = id->legacy_hz;
    }
    c->hz = min_u32(h->f_max, hs_hz);                   /* the only place that writes it: a later set-up goes back to it
                                                         * 여기가 유일한 쓰기 위치다. 이후 재설정할 때도 이 값으로 돌아온다. */
    c->width = h->caps & KW_MMC_CAP_8BIT ? 8 : h->caps & KW_MMC_CAP_4BIT ? 4 : 1;
    if (c->width != 1u) {                               /* a nibble per width; the voltage is not known here: the larger one
                                                         * 버스 폭마다 4비트씩 쓴다. 여기서는 전압을 알 수 없어 더 큰 값을
                                                         * 쓴다. */
        row = EXT_PWR_CL + (c->hz > 26000000u ? 0u : 1u);
        shift = c->width == 8u ? 4u : 0u;
        c->power_class = (uint8_t)max_u32((e[row] >> shift) & 15u, (e[row + 2u] >> shift) & 15u);
    }
    return KW_OK;
}

#if KW_CFG_EMMC_BOOT_WP
/* Write protection of both boot areas until the power goes or RST_n is pulsed. CMD0 leaves it on, so the device may refuse to be told
 * again: that is no error here, and the second reading of EXT_CSD shows whether it is on.
 * 전원이 꺼지거나 RST_n 펄스가 들어올 때까지 두 부팅 영역을 모두 쓰기 보호한다. CMD0으로는 보호가 풀리지 않아 장치가 재설정
 * 요청을 거부할 수 있다. 여기서는 오류로 보지 않으며 EXT_CSD를 두 번째로 읽을 때 활성화 여부를 확인한다. */
static int emmc_boot_protect(const struct kw_device *dev)
{
    uint32_t st;
    int r = emmc_sw(dev, 0x01000000u | EXT_BOOT_WP << 16 | 1u << 8, emmc_card(dev)->cmd6_ms);

    if (r == KW_OK)
        r = emmc_status(dev, &st);
    if (r != KW_OK)
        return r;
    return is_idle(st) ? kw_emmc_status_error(st & ~ST_SWITCH_ERROR) : KW_EIO;
}
#endif

/* The options that are switched on in the device.
 * 장치에서 켜는 옵션이다. */
static int emmc_features(const struct kw_device *dev)
{
    int r = KW_OK;
#if KW_CFG_EMMC_BOOT_WP || KW_CFG_EMMC_ERASE || KW_CFG_EMMC_POWER_OFF_NOTIFY || KW_CFG_EMMC_CACHE
    const struct kw_emmc_card *c = emmc_card(dev);
#endif

#if KW_CFG_EMMC_BOOT_WP
    if (c->boot_blocks != 0u)
        r = emmc_boot_protect(dev);
#endif
#if KW_CFG_EMMC_ERASE
    if (r == KW_OK && c->rev >= 3u)
        r = emmc_switch(dev, EXT_ERASE_GROUP, 1, c->cmd6_ms);
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    if (r == KW_OK && (c->flags & KW_EMMC_F_NOTIFY))
        r = emmc_switch(dev, EXT_POWER_OFF, 1, c->cmd6_ms);
#endif
#if KW_CFG_EMMC_CACHE
    if (r == KW_OK && (c->flags & KW_EMMC_F_CACHE))
        r = emmc_switch(dev, EXT_CACHE_CTRL, 1, c->cmd6_ms);
#endif
    (void)dev;
    return r;
}

/* Behind emmc_identify(): timing, clock, power class, width and features as struct kw_emmc_card has them. Writes none of it, so
 * the same modes come back after every CMD0.
 * emmc_identify() 뒤에 struct kw_emmc_card에 저장된 대로 타이밍, 클럭, 전력 등급, 버스 폭과 기능을 적용한다. 구조체 값은
 * 바꾸지 않아 CMD0을 보낼 때마다 같은 모드로 복귀한다. */
static int emmc_select_modes(const struct kw_device *dev)
{
    const struct kw_mmc_host *h = dev->data;
    const struct kw_emmc_card *c = &h->card;
    struct kw_mmc_ios ios = { .clock_hz = h->actual_hz, .bus_width = 1, .timing = c->timing, .power = KW_MMC_POWER_ON };
    int r = KW_OK;

    if (c->timing == KW_MMC_TIMING_HS) {                /* the timing, then its result, and only then the higher clock: a device
                                                         * 타이밍을 설정하고 결과를 확인한 뒤에만 클럭을 올린다. */
        r = emmc_switch_start(dev, EXT_HS_TIMING, 1, c->cmd6_ms);       /* that has refused must not see it
             * 설정을 거부한 장치에는 높은 클럭이 들어가면 안 된다. */
        if (r == KW_OK)
            r = emmc_set_ios(dev, &ios);
        if (r == KW_OK)
            r = kw_emmc_check(dev);
    }
    if (r == KW_OK) {
        ios.clock_hz = c->hz;
        r = emmc_set_ios(dev, &ios);
    }
    if (r == KW_OK && c->power_class != 0u)
        r = emmc_switch(dev, EXT_POWER_CLASS, c->power_class, c->cmd6_ms);
    if (r == KW_OK && c->width > 1u) {
        r = emmc_switch_start(dev, EXT_BUS_WIDTH, c->width == 8u ? 2u : 1u, c->cmd6_ms);
        ios.bus_width = c->width;
        if (r == KW_OK)
            r = emmc_set_ios(dev, &ios);
        if (r == KW_OK)
            r = kw_emmc_check(dev);
    }
    return r == KW_OK ? emmc_features(dev) : r;
}

/* Is a sequence that ended so to be sent again? One disturbed command must not fail it; an answer of the device or of the host
 * is no disturbance.
 * 이렇게 끝난 명령 시퀀스를 다시 보낼지 판단한다. 한 명령의 전송 장애 때문에 전체가 실패하면 안 된다. 장치나 호스트의 응답은
 * 전송 장애가 아니다. */
static int emmc_disturbed(int r)
{
    return r != KW_OK && r != KW_ENODEV && r != KW_ENOTSUP && r != KW_EINVAL;
}

int kw_emmc_attach(const struct kw_device *dev)
{
    static const struct kw_mmc_ios off = { .bus_width = 1, .timing = KW_MMC_TIMING_LEGACY, .power = KW_MMC_POWER_OFF };
    struct kw_emmc_card *c = emmc_card(dev);
    struct emmc_id id;
    uint32_t left;
    int r = kw_mmc_life(dev, KW_MMC_LIFE_START);        /* on a device in use CMD0 would lose what its cache holds
                                                         * 사용 중인 장치에 CMD0을 보내면 캐시 내용이 사라진다 */

    if (r == KW_OK)
        r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    if (((const struct kw_mmc_host *)dev->data)->max_blocks == 0u) {
        kw_mmc_host_unlock(dev);                        /* no transfer would ever end / 어떤 전송도 끝날 수 없다 */
        return KW_EINVAL;
    }
    for (left = KW_CFG_EMMC_RETRIES; ; left--) {
        memset(c, 0, sizeof *c);
        r = emmc_identify(dev, &id);
        if (r == KW_OK)
            r = emmc_ext_csd(dev, &id, 0);
        if (r == KW_OK)
            r = emmc_select_modes(dev);
        if (r == KW_OK)
            r = emmc_ext_csd(dev, &id, 1);              /* no way back to a narrower bus: a broken line has to be seen
                                                         * 더 좁은 버스로 돌아가지 않는다. 끊긴 라인을 감지해야 한다. */
        if (!emmc_disturbed(r) || left == 0u)
            break;
    }
    if (r == KW_OK)
        c->state = KW_EMMC_ST_READY;
    else
        (void)emmc_set_ios(dev, &off);
    kw_mmc_host_unlock(dev);
    return r;
}

/* ---- write cache of the device -----------------------------------------------------------------------------------------
 * 장치 쓰기 캐시 */

#if KW_CFG_EMMC_CACHE
/* The device tells once that a flush has failed, and what it could not store may be gone then: the next flush has nothing to do
 * and ends well. So a flush is never repeated behind an error that the device names, nor behind a status that nobody has seen. One
 * repeat is for a CMD6 that was disturbed: the status behind it names no error, or only that this command never arrived.
 * 장치는 플러시 실패를 한 번만 알린다. 그때 저장하지 못한 내용이 사라지면 다음 플러시는 할 일이 없어 성공한다. 따라서 장치가
 * 오류를 보고했거나 상태를 확인하지 못했으면 플러시를 다시 시도하지 않는다. CMD6 전송에 장애가 있어 그 뒤의 상태에 오류가
 * 없거나 명령이 도착하지 않았다는 오류만 있을 때 한 번 재시도한다. */
static int emmc_flush(const struct kw_device *dev)
{
    uint32_t st, i;
    int r;

    for (i = 0; ; i++) {
        r = emmc_switch_start(dev, EXT_FLUSH_CACHE, 1, EMMC_FLUSH_MS);
        if (r == KW_OK)
            return kw_emmc_check(dev);
        if (i != 0u || kw_emmc_wait_busy(dev, EMMC_FLUSH_MS) != KW_OK || emmc_status(dev, &st) != KW_OK || !is_idle(st) ||
            kw_emmc_status_error(st & ~ST_COM_CRC) != KW_OK)
            return r;
    }
}

int kw_emmc_flush(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r = KW_OK;

    if (c->flags & KW_EMMC_F_DIRTY) {                   /* also behind a loss: what was written since then can be stored
                                                         * 유실 뒤에도 그 이후에 쓴 내용은 저장할 수 있다 */
        r = emmc_flush(dev);
        if (r == KW_OK)
            c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
        else
            kw_emmc_settle(dev);
    }
    if (c->lost) {                                      /* told once / 한 번만 알린다 */
        c->lost = 0;
        if (r == KW_OK)
            r = KW_EIO;
    }
    return r;
}

/* CMD0 empties the cache: what is in it goes to the medium before, or its loss is noted.
 * CMD0은 캐시를 비운다. 그 전에 내용을 매체에 쓰거나 유실을 기록한다. */
static void emmc_save_cache(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);

    if ((c->flags & KW_EMMC_F_DIRTY) &&
        (kw_emmc_wait_busy(dev, EMMC_FLUSH_MS) != KW_OK || emmc_switch(dev, EXT_FLUSH_CACHE, 1, EMMC_FLUSH_MS) != KW_OK))
        c->lost = 1;
    c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
}

#else
static void emmc_save_cache(const struct kw_device *dev) { (void)dev; }
#endif

/* ---- transfers ---------------------------------------------------------------------------------------------------------
 * 데이터 전송 */

/* A card that is stale, from CMD0 to the modes it had. Neither a data phase nor a large buffer: this runs deep in the stack of a
 * file system, when things go wrong already. After two failures in a row the card stays unusable until the next resume or
 * kw_emmc_restart().
 * 오래된 카드 상태를 CMD0부터 원래 모드까지 복구한다. 이미 문제가 생겨 파일 시스템의 깊은 호출 경로에서 실행되므로 데이터
 * 단계나 큰 버퍼를 쓰지 않는다. 두 번 연속 실패하면 다음 재개 또는 kw_emmc_restart()까지 카드를 쓸 수 없다. */
static int emmc_reinit(const struct kw_device *dev)
{
    struct kw_emmc_card *c = emmc_card(dev);
    struct emmc_id id;                                  /* what it gets was used by attach
                                                         * 넘겨받은 값은 연결할 때 사용한 값이다 */
    uint32_t i;
    int r = KW_EIO;

    if (c->fails < 2u) {
        emmc_save_cache(dev);
        for (i = 0; i < 2u; i++) {
            r = emmc_identify(dev, &id);
            if (r == KW_OK)
                r = emmc_select_modes(dev);
            if (!emmc_disturbed(r))
                break;
        }
        if (r == KW_OK) {
            c->state = KW_EMMC_ST_READY;
            c->fails = 0;
            return KW_OK;
        }
        c->fails++;
    }
    if (c->fails >= 2u)
        c->state = KW_EMMC_ST_FAILED;
    return r == KW_ENODEV ? KW_EIO : r;                 /* the device was there: "not fitted" is no answer now
                                                         * 이미 확인한 장치라 이제는 미장착으로 답할 수 없다 */
}

int kw_emmc_again(const struct kw_device *dev, uint32_t *left)
{
    if (kw_emmc_recover(dev) == KW_OK && *left != 0u && *left != EMMC_RENEWED) {
        (*left)--;
        return 1;
    }
    emmc_card(dev)->state = KW_EMMC_ST_STALE;
    if (*left == EMMC_RENEWED || emmc_reinit(dev) != KW_OK)
        return 0;
    *left = EMMC_RENEWED;
    return 1;
}

int kw_emmc_enter(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    uint32_t limit;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    if (c->state == KW_EMMC_ST_STALE) {
        int r = emmc_reinit(dev);

        if (r != KW_OK)
            return r;
    } else if (c->state != KW_EMMC_ST_READY) {
        return c->state == KW_EMMC_ST_FAILED ? KW_EIO : KW_ENODEV;
    }
    limit = area == KW_EMMC_AREA_USER ? c->sec_count : c->boot_blocks;
    return KW_GUARD_CHECK(EMMC_L2, limit != 0u && kw_span_ok(block, count, limit)) ? KW_OK : KW_EINVAL;
}

/* ---- the issue check ---------------------------------------------------------------------------------------------------
 * 명령 전송 전 검사 */
/* It shares nothing with kw_emmc_enter(): neither the numbers nor the time at which it is asked.
 * kw_emmc_enter()와는 검사에 쓰는 숫자도 검사 시점도 공유하지 않는다. */
int kw_emmc_guard(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    const struct kw_seal *top = area == KW_EMMC_AREA_USER ? &c->top_user : &c->top_boot;
    uint32_t site = KW_GUARD_SITE_SEAL;
    /* Sector or byte addresses, stored twice: by a wrong answer every request would go to another place of the device.
     * 섹터 주소인지 바이트 주소인지 두 번 저장한다. 판단이 틀리면 모든 요청이 장치의 다른 위치로 가기 때문이다. */
    int mode = c->shift == (c->flags & KW_EMMC_F_SECTOR ? 0u : EMMC_BLOCK_SHIFT);

    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(top)) && KW_GUARD_CHECK(EMMC_MODE, mode)) {
        if (KW_GUARD_CHECK(EMMC_L4, area <= KW_EMMC_AREA_BOOT2 && count != 0u && kw_span_ok(block, count, top->v) &&
                                    (c->shift == 0u || kw_span_ok(block, count, EMMC_BYTE_BLOCKS))))
            return KW_OK;
        site = KW_GUARD_SITE_EMMC;
    }
    return kw_guard_trip(site, block, count);
}

/* A selection that went wrong would send a block number of a boot area into the user area: a range that is good in both.
 * 영역을 잘못 선택하면 부팅 영역의 블록 번호가 사용자 영역으로 전달된다. 두 영역 모두에서 유효한 범위일 수 있다. */
int kw_emmc_issue(const struct kw_device *dev, uint32_t area, uint32_t block, uint32_t count, uint32_t most, uint32_t *arg)
{
    const struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!KW_GUARD_CHECK(EMMC_L4, area == c->area && count <= most))
        return kw_guard_trip(KW_GUARD_SITE_EMMC, block, count);
    r = kw_emmc_guard(dev, area, block, count);
    if (r == KW_OK)
        *arg = block << c->shift;                       /* below EMMC_BYTE_BLOCKS: it fits
                                                         * EMMC_BYTE_BLOCKS 미만이므로 범위 안에 들어간다 */
    return r;
}

int kw_emmc_judged(int r, uint32_t block, uint32_t count)
{
    if (!KW_GUARD_CHECK(EMMC_CARD, r != KW_EINVAL))
        (void)kw_guard_trip(KW_GUARD_SITE_EMMC_CARD, block, count);
    return r;
}

/* The host saw no data of a read. KW_EIO if the device cannot read the block and says so: no trouble of the device, or of the bus.
 * 호스트가 읽기 데이터를 받지 못했다. 장치가 그 블록을 읽을 수 없다고 알려 오면 KW_EIO: 장치나 버스의 문제가 아니다. */
__attribute__((noinline))                               /* a transfer that goes well carries neither its code nor its stack
                                                         * 정상으로 끝나는 전송은 이 코드도 스택도 부담하지 않는다 */
static int emmc_no_data(const struct kw_device *dev)
{
    uint32_t st;

    return emmc_status(dev, &st) == KW_OK && (st & ST_UNREADABLE) != 0u ? KW_EIO : KW_ETIMEOUT;
}

/* One attempt at n blocks, at most what the host takes at once.
 * n개 블록을 한 번 전송해 본다. 호스트가 한 번에 받을 수 있는 양을 넘지 않는다. */
static int emmc_attempt(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t n, uint32_t op)
{
    struct kw_mmc_host *h = dev->data;
    int rel = KW_CFG_EMMC_RELIABLE && op == EMMC_OP_WRITE_REL, many = n > 1u || rel, r, said;
    struct kw_mmc_req q = { .buf = buf, .blocks = (uint16_t)n };        /* max_blocks has 16 bits, and n is at most that
         * max_blocks는 16비트이고 n은 그 이하이다 */

    r = kw_emmc_issue(dev, area, block, n, h->max_blocks, &q.arg);
    if (r != KW_OK)
        return r;
    if (op == EMMC_OP_READ) {
        q.opcode = many ? EMMC_READ_MANY : EMMC_READ_ONE;
        q.flags = KW_MMC_RSP_R1 | KW_MMC_DATA_READ;
        q.timeout_ms = (uint16_t)min_u32(1000u + 100u * n, 65535u);
    } else {
        q.opcode = many ? EMMC_WRITE_MANY : EMMC_WRITE_ONE;
        q.flags = KW_MMC_RSP_R1 | KW_MMC_DATA_WRITE;
        q.timeout_ms = (uint16_t)min_u32(3000u + 600u * n, 65535u);
#if KW_CFG_EMMC_CACHE
        if (!rel && (h->card.flags & KW_EMMC_F_CACHE))
            h->card.flags |= KW_EMMC_F_DIRTY;
#endif
    }
    if (many) {                                         /* the count of the very next command: nothing may come between
                                                         * 바로 다음 명령의 개수다. 중간에 다른 명령이 끼면 안 된다. */
        r = kw_emmc_cmd(dev, EMMC_BLOCK_COUNT, n | (rel ? EMMC_RELIABLE_BIT : 0u), KW_MMC_RSP_R1, &q.resp[0]);
        if (r == KW_OK)
            r = kw_emmc_status_error(q.resp[0]);
        if (r != KW_OK)
            return r == KW_ETIMEOUT ? r : KW_EIO;       /* the address has not been sent: no such error can be meant
                                                         * 아직 주소를 보내지 않아 그런 오류일 수 없다 */
    }
    r = kw_mmc_owner_request(dev, &q);
    said = kw_emmc_status_error(q.resp[0]);
    if (said == KW_EINVAL || said == KW_EPERM) {        /* the device moved no data, for the host that is a time-out
                                                         * 장치가 데이터를 옮기지 않아 호스트에서는 타임아웃이다 */
        (void)kw_emmc_judged(said, block, n);
        return kw_emmc_recover(dev) == KW_OK ? said : KW_EIO;
    }
    if (r == KW_OK)
        r = said;
    if (r == KW_ETIMEOUT && op == EMMC_OP_READ)
        r = emmc_no_data(dev);
    if (r == KW_OK && op != EMMC_OP_READ)
        r = kw_emmc_wait_busy(dev, min_u32(2000u + 500u * n, EMMC_BUSY_MAX_MS));
    /* Only here the device tells of errors while it programmed.
     * 장치가 기록 중의 오류를 알리는 곳은 여기뿐이다. */
    return r == KW_OK ? kw_emmc_judged(kw_emmc_check(dev), block, n) : r;
}

/* n blocks, whatever it takes. A write is repeated as a whole: what a failed attempt left on the medium is not defined.
 * 필요한 처리를 거쳐 n개 블록을 전송한다. 실패한 뒤 매체에 무엇이 남았는지 보장할 수 없어 쓰기는 전체를 다시 시도한다. */
static int emmc_chunk(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t n, uint32_t op)
{
    uint32_t left = KW_CFG_EMMC_RETRIES;
    int r;

    for (;;) {
        r = emmc_attempt(dev, area, block, buf, n, op);
        if (r == KW_OK || r == KW_EINVAL || r == KW_EPERM || r == KW_EGUARD || !kw_emmc_again(dev, &left))
            return r;
        if (left == EMMC_RENEWED && area != KW_EMMC_AREA_USER && kw_emmc_area_begin(dev, area) != KW_OK)
            return r;                                   /* CMD0 has selected the user area / CMD0이 사용자 영역을 선택했다 */
    }
}

int kw_emmc_transfer(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count, uint32_t op)
{
    const struct kw_mmc_host *h = dev->data;
    uint8_t *p = buf;
    int r = kw_emmc_guard(dev, area, block, count);

    if (r == KW_OK && area != KW_EMMC_AREA_USER)
        r = kw_emmc_area_begin(dev, area);
    if (r != KW_OK)
        return r;
    while (r == KW_OK && count != 0u) {
        uint32_t n = min_u32(count, h->max_blocks);

        r = emmc_chunk(dev, area, block, p, n, op);
        block += n;
        p += n * KW_MMC_BLOCK;
        count -= n;
        if (r == KW_OK && count != 0u)
            r = kw_emmc_may(dev, area, block, count, op);       /* others may have tripped or closed the area meanwhile
                                                                 * 그사이에 다른 쪽에서 보호 검사가 실패했거나 영역을 닫았을 수
                                                                 * 있다 */
    }
    return area != KW_EMMC_AREA_USER ? kw_emmc_area_end(dev, r) : r;
}

/* ---- the end of the use ------------------------------------------------------------------------------------------------
 * 사용 종료 */

/* The device before its clock or its power goes. suspend: with the sleep command, if the option is on. An error is that of the
 * flush, and nothing has changed then. A card that is not READY gets no command; KW_EIO, once, if acknowledged data may be
 * gone with it.
 * 장치의 클럭이나 전원을 끄기 전에 처리한다. suspend에서 옵션이 켜져 있으면 절전 명령도 보낸다. 오류는 플러시 오류이며 이때는
 * 아무것도 바뀌지 않는다. READY가 아닌 카드에는 명령을 보내지 않는다. 장치가 확인한 데이터가 유실됐을 수 있으면 한 번만
 * KW_EIO를 반환한다. */
static int emmc_park(const struct kw_device *dev, int suspend)
{
    int r = KW_OK, sleep = KW_CFG_EMMC_SLEEP && suspend;
#if KW_CFG_EMMC_CACHE || KW_CFG_EMMC_SLEEP || KW_CFG_EMMC_POWER_OFF_NOTIFY
    struct kw_emmc_card *c = emmc_card(dev);

    if (c->state != KW_EMMC_ST_READY) {
        if (KW_CFG_EMMC_CACHE && (c->lost || (c->flags & KW_EMMC_F_DIRTY))) {
            c->lost = 0;
            c->flags &= (uint8_t)~KW_EMMC_F_DIRTY;
            r = KW_EIO;
        }
        return r;
    }
    r = kw_emmc_flush(dev);
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    /* No status afterwards: any command but the two that lead to sleep would take the notification back. A device that refuses
     * or is still busy at the end of the limit gets nothing more.
     * 이후에는 상태를 묻지 않는다. 절전으로 이어지는 두 명령 외의 명령은 모두 알림을 취소하기 때문이다. 거부하거나 제한 시간이
     * 끝나도 여전히 busy인 장치에는 더 이상 명령을 보내지 않는다. */
    if (r == KW_OK && (c->flags & KW_EMMC_F_NOTIFY)) {
        if (sleep && c->rev >= 7u)                      /* SLEEP_NOTIFICATION, its time in units of 10 us
                                                         * SLEEP_NOTIFICATION 시간은 10 us 단위다 */
            sleep = emmc_switch_start(dev, EXT_POWER_OFF, 4,
                                      min_u32((1u << c->sleep_exp) / 100u + 1u, EMMC_BUSY_MAX_MS)) == KW_OK;
        else                                            /* POWER_OFF_SHORT / POWER_OFF_SHORT 알림 */
            sleep &= emmc_switch_start(dev, EXT_POWER_OFF, 2, max_u32(c->cmd6_ms, 1000u)) == KW_OK;
    }
#endif
    if (r == KW_OK && sleep) {
        (void)kw_emmc_cmd(dev, EMMC_SELECT, 0, KW_MMC_RSP_NONE, NULL);
        (void)kw_emmc_cmd(dev, EMMC_SLEEP, EMMC_RCA_ARG | EMMC_SLEEP_BIT, KW_MMC_RSP_R1B, NULL);
        (void)kw_emmc_wait_busy(dev, EMMC_SLEEP_MS);
    }
    return r;
}

int kw_emmc_detach(const struct kw_device *dev, int park)
{
    struct kw_emmc_card *c = emmc_card(dev);
    int r = kw_mmc_life(dev, KW_MMC_LIFE_STOP);

    if (r != KW_OK)
        return r;
    if (park)
        r = emmc_park(dev, 1);
    kw_drv_udelay(100u);                                /* the caller stops the clock: see emmc_set_ios()
                                                         * 호출자가 클럭을 멈춘다. emmc_set_ios()를 참고한다. */
    if (r == KW_OK)
        c->state = KW_EMMC_ST_NONE;
    return r;
}

/* The next two are not exported: a reset of the board is the business of the firmware.
 * 다음 두 함수는 내보내지 않는다. 보드 리셋은 펌웨어가 담당한다. */
int kw_emmc_quiesce(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!kw_dev_is_ready(dev))                          /* before the lock: a host that was never probed has none
                                                         * 잠금 전에 확인한다. 탐색하지 않은 호스트에는 잠금이 없다. */
        return KW_ENODEV;
    r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    r = emmc_park(dev, 0);
    if (c->state != KW_EMMC_ST_NONE)
        c->state = KW_EMMC_ST_QUIET;
    kw_mmc_host_unlock(dev);
    return r;
}

int kw_emmc_restart(const struct kw_device *dev)
{
    KW_DEVICE_REQUIRE(MMC, dev);
    struct kw_emmc_card *c = emmc_card(dev);
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    r = kw_mmc_host_lock(dev);
    if (r != KW_OK)
        return r;
    if (c->state == KW_EMMC_ST_NONE) {
        r = KW_ENODEV;
    } else {
        c->fails = 0;
        c->state = KW_EMMC_ST_STALE;
        r = emmc_reinit(dev);
    }
    kw_mmc_host_unlock(dev);
    return r;
}
