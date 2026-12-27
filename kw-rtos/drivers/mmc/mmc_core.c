/* Class core "mmc": the lock of a host, its class part, and the door through which every command of the eMMC subsystem leaves
 * (mmc_owner.h). The protocol is in subsys/emmc, which the line of the class in dts/bindings/classes.json brings into every image
 * that has an eMMC host.
 *
 * The door shares no number with the subsystem and does not include its header: opcodes, bytes of EXT_CSD and the rules for
 * arguments stand here a second time, so that a wrong constant, a truncated count or a value that somebody has overwritten there
 * arrives as a command that has no row or no room.
 * "mmc" 클래스 코어는 호스트 잠금, 클래스 부분, eMMC 서브시스템의 모든 명령이 통과하는 검사 지점(mmc_owner.h)을 담당한다.
 * 프로토콜은 subsys/emmc에 있으며 dts/bindings/classes.json의 클래스 항목이 eMMC 호스트가 있는 모든 이미지에 이를 포함시킨다.
 * 검사 코드는 서브시스템과 숫자 상수를 공유하지 않고 헤더도 포함하지 않는다. opcode, EXT_CSD의 바이트 위치, 인수 규칙을
 * 여기에도 정의해 서브시스템의 잘못된 상수, 잘린 개수, 덮어쓴 값이 표에 없거나 범위를 벗어난 명령으로 드러나게 한다. */
#include <stddef.h>
#include <string.h>
#include "devicetree_generated.h"
#include <kw/guard.h>
#include <kw/kw.h>
#include <kw/kw_atomic.h>
#include "mmc/mmc_owner.h"

#if !KW_CFG_EMMC
#error "a devicetree with an eMMC host needs KW_CFG_EMMC=1: set it in the options of the board, or disable the node"
#endif

/* ---- what the door knows of each host ---------------------------------------------------------------------------------
 * 검사 코드가 각 호스트에 대해 관리하는 정보 */
#if KW_CFG_SIM_BUS
const struct kw_device *kw_mmc_test_host;
uint32_t kw_mmc_door_plain;
void (*kw_mmc_door_refused)(const struct kw_device *host, const struct kw_mmc_req *req);
#define MMC_ROWS    (KW_DT_MMC_HOSTS + 1u)
#define MMC_ROW(i)  ((i) < KW_DT_MMC_HOSTS ? kw_mmc_hosts[i] : kw_mmc_test_host)
#define MMC_PLAIN   (kw_mmc_door_plain != 0u)
#else
#define MMC_ROWS    KW_DT_MMC_HOSTS
#define MMC_ROW(i)  (kw_mmc_hosts[i])
#define MMC_PLAIN   0
#endif

/* One for each row of kw_mmc_hosts[], written under the lock of the host. `area` and the notes are made of what went out on the
 * wire and of nothing else: struct kw_emmc_card.area is what the device has confirmed. An address command needs both to agree.
 * kw_mmc_hosts[]의 행마다 하나씩 두고 호스트 잠금을 잡고 쓴다. `area`와 기록은 실제 선에 보낸 내용만으로 만든다. struct
 * kw_emmc_card.area는 장치가 확인한 값이다. 주소를 쓰는 명령에는 두 값이 일치해야 한다. */
static struct mmc_door {
    uint32_t pass;                      /* open for one operation: mmc_pass_open(). Every other value is closed
                                         * mmc_pass_open()으로 작업 한 번에 한해 연다. 다른 모든 값은 닫힌 상태다. */
    uint32_t from, to;                  /* blocks of the last CMD35 and CMD36 / 마지막 CMD35와 CMD36의 블록 */
    uint16_t count;                     /* blocks of the CMD23 that was the last command; 0: it was another one
                                         * 직전 명령이 CMD23이면 그 블록 수, 다른 명령이면 0이다. */
    uint8_t  area;                      /* the area that is selected; MMC_AREA_UNSURE / 선택한 영역. MMC_AREA_UNSURE 참조. */
    uint8_t  ends;                      /* how much of an erase sequence has been sent: 1: CMD35, 2: CMD36, too
                                         * 지우기 명령 열에서 1이면 CMD35까지, 2이면 CMD36까지 보냈다. */
} mmc_doors[MMC_ROWS];
#define MMC_AREA_UNSURE 0xFFu           /* a selection is under way or has failed, or the device was reset: CMD0 is next
                                         * 선택 중이거나 선택에 실패했거나 장치가 리셋되었다. 다음 명령은 CMD0이다. */

/* The row of a device; MMC_ROWS: it has none, so it is no eMMC host, and its data are not looked at.
 * 장치의 행 번호다. MMC_ROWS이면 행이 없는 장치로 eMMC 호스트가 아니므로 데이터를 확인하지 않는다. */
static inline __attribute__((always_inline)) uint32_t mmc_row(const struct kw_device *host)
{
    uint32_t i = 0u;

    while (i < MMC_ROWS && (MMC_ROW(i) != host || host == NULL))
        i++;
    return i;
}

/* Bit 0 is set, because the address of a thread is even: never 0. It names the thread and the row.
 * 스레드 주소는 짝수라 비트 0을 켜면 절대 0이 되지 않는다. 스레드와 행을 식별한다. */
static inline uint32_t mmc_pass_open(uint32_t row, const kw_thread_t *me)
{
    return (uint32_t)(uintptr_t)me ^ (0x4B4D0001u ^ row << 8);
}

/* The issue check. It does not rely on anything that the door has looked at. An interrupt handler has no pass, also when it has
 * interrupted the thread that has one. The pass is used up here: code that the operation calls runs in the same thread.
 * 명령 전송 직전 검사다. 앞서 진입 시 확인한 내용에 의존하지 않는다. 인터럽트 핸들러가 허가받은 스레드를 중단했어도 핸들러
 * 자체에는 허가가 없다. 이 작업이 호출하는 코드도 같은 스레드에서 실행되므로 허가를 여기서 소진한다. */
int kw_mmc_pass(const struct kw_device *host, uint32_t what)
{
    const uint32_t row = mmc_row(host);

    kw_barrier();
    if (KW_GUARD_CHECK(MMC_PASS, row < MMC_ROWS && mmc_doors[row].pass == mmc_pass_open(row, kw_thread_self()) && !kw_is_in_isr())) {
        if (row < MMC_ROWS)
            mmc_doors[row].pass = 0u;
        return KW_OK;
    }
    return kw_guard_trip(KW_GUARD_SITE_MMC_PASS, (uint32_t)(uintptr_t)host, what);
}

/* The state has one writer, the driver core, and `row` says that the state is that of the device and not of a copy. The core also calls
 * remove() behind a probe() whose interrupt line was refused, in the state of a start.
 * 상태는 드라이버 코어만 쓰며 `row`로 복사본이 아닌 실제 장치의 상태임을 확인한다. probe() 뒤 인터럽트 선이 거부되면 코어는
 * 시작 중인 상태에서 remove()도 호출한다. */
int kw_mmc_life(const struct kw_device *host, uint32_t what)
{
    if (KW_GUARD_CHECK(MMC_LIFE, mmc_row(host) < MMC_ROWS && (kw_dev_state(host) == KW_DEV_STARTING ||
                                                             (what == KW_MMC_LIFE_STOP && kw_dev_state(host) == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_MMC_PASS, (uint32_t)(uintptr_t)host, what);
}

/* ---- the class part ----------------------------------------------------------------------------------------------------
 * 클래스 부분 */
void kw_mmc_host_init(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;
    const uint32_t row = mmc_row(dev);
#if KW_CFG_MMC_DMA
    const uint8_t stuck = h->stuck;
#endif

    if (row < MMC_ROWS)
        mmc_doors[row] = (struct mmc_door){ .area = MMC_AREA_UNSURE };
    /* The mark of a controller that may still master the bus survives another probe; everything else starts anew.
     * 아직 버스 마스터로 동작할 수 있는 컨트롤러의 표시는 다시 probe해도 유지한다. 나머지는 모두 새로 시작한다. */
    (void)kw_drv_class_part(dev, sizeof(*h), &h->lock);
    memset((uint8_t *)h + offsetof(struct kw_mmc_host, wait), 0, sizeof(*h) - offsetof(struct kw_mmc_host, wait));
#if KW_CFG_MMC_DMA
    h->stuck = stuck;
#endif
}

#if KW_CFG_MMC_DMA
void kw_mmc_host_stuck(const struct kw_device *dev, int fenced, uint32_t flags)
{
    struct kw_mmc_host *h = dev->data;

    h->stuck = fenced != 0 ? KW_MMC_STUCK_FENCED : KW_MMC_STUCK_LOOSE;
    if (fenced == 0 && (flags & KW_MMC_DATA_READ) != 0u)
        kw_fatal_hook(7, NULL);
}
#endif

int kw_mmc_host_lock(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;

    if (!kw_drv_can_block())
        return KW_EISR;             /* a command may take seconds: refused before anything is sent
                                     * 명령에 몇 초가 걸릴 수 있어 아무것도 보내기 전에 거부한다. */
    return kw_drv_mutex_lock(&h->lock);
}

void kw_mmc_host_unlock(const struct kw_device *dev)
{
    struct kw_mmc_host *h = dev->data;

    kw_drv_mutex_unlock(&h->lock);
}

/* ---- the judge: may an eMMC of this system get this command? ---------------------------------------------------------------
 * 이 시스템의 eMMC에 보낼 수 있는 명령인지 판정한다. */
/* The rule of an opcode. 0: it is never sent. The two flags of the data phase are those of kw_mmc_req.flags.
 * opcode의 규칙이다. 0이면 절대 보내지 않는다. 데이터 단계의 두 플래그는 kw_mmc_req.flags와 같다. */
#define RULE_SENT   0x01u
#define RULE_ARG    0x02u               /* mmc_arg_ok() / mmc_arg_ok()로 검사한다. */
#define RULE_ADDR   0x04u               /* the argument is an address / 인수가 주소다. */
#define RULE_MANY   0x08u               /* as many blocks as the CMD23 directly before has said; else a data phase has one
                                         * 바로 앞 CMD23이 지정한 블록 수를 쓴다. 그 외 데이터 단계는 한 블록이다. */
#define RULE_ENDS   0x10u               /* a part of an erase sequence / 지우기 명령 열의 일부다. */
#define RULE_READ   KW_MMC_DATA_READ
#define RULE_WRITE  KW_MMC_DATA_WRITE
#define RULE_DATA   (RULE_READ | RULE_WRITE)
static const uint8_t mmc_rules[39] = {
    [0] = RULE_SENT | RULE_ARG,
    [1] = RULE_SENT, [2] = RULE_SENT, [3] = RULE_SENT,
#if KW_CFG_EMMC_SLEEP
    [5] = RULE_SENT,
#endif
    [6] = RULE_SENT | RULE_ARG,
    [7] = RULE_SENT,
    [8] = RULE_SENT | RULE_READ,
    [9] = RULE_SENT, [12] = RULE_SENT, [13] = RULE_SENT,
    [17] = RULE_SENT | RULE_READ | RULE_ADDR,
    [18] = RULE_SENT | RULE_READ | RULE_ADDR | RULE_MANY,
    [23] = RULE_SENT | RULE_ARG,
    [24] = RULE_SENT | RULE_WRITE | RULE_ADDR,
    [25] = RULE_SENT | RULE_WRITE | RULE_ADDR | RULE_MANY,
#if KW_CFG_EMMC_ERASE
    [35] = RULE_SENT | RULE_ADDR | RULE_ENDS,
    [36] = RULE_SENT | RULE_ADDR | RULE_ENDS | RULE_ARG,
    [38] = RULE_SENT | RULE_ENDS | RULE_ARG,
#endif
};

/* The bytes of EXT_CSD that CMD6 may change, all of them volatile. A new one needs a row here and a named function in the subsystem.
 * CMD6이 바꿀 수 있는 EXT_CSD 바이트로 모두 휘발성이다. 새 항목을 추가하려면 여기 행 하나와 서브시스템에 이름을 붙인 전용
 * 함수가 필요하다. */
#define SET_BITS    1u                  /* access modes / 접근 모드 */
#define CLEAR_BITS  2u
#define WRITE_BYTE  3u
#define MMC_PARTITION_CONFIG 179u
static const struct mmc_switch {
    uint8_t  index, access;
    uint16_t values;                    /* bit n: value n is allowed / 비트 n이 켜지면 값 n을 허용한다. */
} mmc_switches[] = {
#if KW_CFG_EMMC_CACHE
    { 32, WRITE_BYTE, 1u << 1 },                            /* FLUSH_CACHE / FLUSH_CACHE 실행 */
    { 33, WRITE_BYTE, 1u << 1 },                            /* CACHE_CTRL: on / CACHE_CTRL 켜기 */
#endif
#if KW_CFG_EMMC_POWER_OFF_NOTIFY
    { 34, WRITE_BYTE, 1u << 1 | 1u << 2 | 1u << 4 },        /* POWER_OFF_NOTIFICATION: powered on, off short, sleep
                                                             * POWER_OFF_NOTIFICATION은 전원 켜짐, 짧은 전원 끄기, 절전이다. */
#endif
#if KW_CFG_EMMC_BOOT_WP
    { 173, SET_BITS, 1u << 1 },                             /* BOOT_WP: until power-off. Never for good, never a disable bit
                                                             * BOOT_WP는 전원을 끌 때까지 적용한다. 영구 설정과 비활성화 비트는
                                                             * 허용하지 않는다. */
#endif
#if KW_CFG_EMMC_ERASE
    { 175, WRITE_BYTE, 1u << 1 },                           /* ERASE_GROUP_DEF / ERASE_GROUP_DEF 설정 */
#endif
    { MMC_PARTITION_CONFIG, SET_BITS, 1u << 1 | 1u << 2 },  /* a boot area. Never the boot source, never the RPMB
                                                             * 부팅 영역이다. 부팅 소스나 RPMB는 허용하지 않는다. */
    { MMC_PARTITION_CONFIG, CLEAR_BITS, 1u << 7 },          /* the user area / 사용자 영역 */
    { 183, WRITE_BYTE, 1u << 1 | 1u << 2 },                 /* BUS_WIDTH: 4, 8 / BUS_WIDTH는 4 또는 8이다. */
    { 185, WRITE_BYTE, 1u << 1 },                           /* HS_TIMING: high speed / HS_TIMING은 고속이다. */
    { 187, WRITE_BYTE, 0xFFFEu },                           /* POWER_CLASS: 1 to 15 / POWER_CLASS는 1~15다. */
};

static int mmc_switch_ok(const struct mmc_door *d, uint32_t arg)
{
    const uint32_t access = arg >> 24, index = arg >> 16 & 0xFFu, value = arg >> 8 & 0xFFu;
    uint32_t i;

    /* Bits that are set one after the other add up: 1 and then 2 would be the RPMB.
     * 잇따라 설정한 비트는 누적된다. 1을 설정한 뒤 2를 설정하면 RPMB가 된다. */
    if ((arg & 0xFFu) != 0u || value > 15u || (index == MMC_PARTITION_CONFIG && access == SET_BITS && d->area != 0u))
        return 0;
    for (i = 0u; i < sizeof mmc_switches / sizeof mmc_switches[0]; i++)
        if (mmc_switches[i].index == index && mmc_switches[i].access == access)
            return (int)(mmc_switches[i].values >> value & 1u);
    return 0;
}

/* The argument of a command with RULE_ARG.
 * RULE_ARG가 있는 명령의 인수 */
static int mmc_arg_ok(const struct mmc_door *d, uint32_t opcode, uint32_t arg)
{
    switch (opcode) {
    case 0u:
        return arg == 0u;               /* not the ones for the pre-idle state and for the boot operation
                                         * 유휴 진입 전 상태와 부팅 작업용 값은 제외한다. */
    case 6u:
        return mmc_switch_ok(d, arg);
    case 23u:                           /* the count, and with the option the request for a reliable write
                                         * 개수와, 옵션이 켜져 있으면 신뢰성 쓰기 요청 */
        return (arg & 0xFFFFu) != 0u && (arg & (KW_CFG_EMMC_RELIABLE ? 0x7FFF0000u : 0xFFFF0000u)) == 0u;
    case 36u:
        return d->ends == 1u;
    default:                            /* 38: trim or discard. No erase of whole groups, nothing secure
                                         * 38은 trim 또는 discard다. 그룹 전체 지우기나 보안 작업은 허용하지 않는다. */
        return d->ends == 2u && d->from <= d->to && (arg == 1u || arg == 3u);
    }
}

/* KW_OK, or why the command is not sent. It notes the ends of an erase, which count once the host has taken them (d->ends). Not a part
 * of its caller, whose frame lies below that of the host, and which most commands leave without coming here.
 * KW_OK 또는 명령을 보내지 않는 이유를 반환한다. 지우기 범위의 양 끝을 기록하며 호스트가 받아들인 뒤에 유효하다(d->ends).
 * 호출자 프레임 위에 호스트의 프레임이 쌓이고 대부분의 명령은 여기까지 오지 않고 호출자에서 끝나므로 별도 함수로 둔다. */
static __attribute__((noinline)) int mmc_judge(const struct kw_device *host, struct mmc_door *d, const struct kw_mmc_req *req, uint32_t rule)
{
    const struct kw_emmc_card *c = &((const struct kw_mmc_host *)host->data)->card;
    const struct kw_seal *top = d->area == 0u ? &c->top_user : &c->top_boot;
    const uint32_t shift = c->shift & 31u, many = (rule & RULE_MANY) != 0u;
    const int changes = (rule & RULE_WRITE) != 0u || req->opcode == 38u;
    uint32_t block = req->arg >> shift, n = 1u;

    if (!KW_GUARD_CHECK(MMC_CMD, rule != 0u && (req->flags & RULE_DATA) == (rule & RULE_DATA) &&
                                 ((rule & RULE_DATA) == 0u || (req->blocks == (many ? d->count : 1u) && req->blocks != 0u &&
                                                               (many || d->count == 0u))) &&
                                 ((rule & RULE_ARG) == 0u || mmc_arg_ok(d, req->opcode, req->arg))))
        return kw_guard_trip(KW_GUARD_SITE_MMC_CMD, req->opcode, req->arg);
    if ((rule & RULE_ADDR) != 0u) {
        n = many ? req->blocks : 1u;
        /* The area as the wire and the device tell it, the address as the device will read it, and no erase whose end lies before
         * its start.
         * 전송 내용과 장치가 가리키는 영역, 장치가 해석할 주소를 확인한다. 끝이 시작보다 앞선 지우기는 허용하지 않는다. */
        if (!KW_GUARD_CHECK(MMC_WIRE, d->area == c->area && d->area <= 2u && block << shift == req->arg &&
                                      (req->opcode != 36u || d->from <= block) &&
                                      kw_seal_ok(top) && kw_span_ok(block, n, top->v)))
            return kw_guard_trip(KW_GUARD_SITE_MMC_CMD, req->opcode, req->arg);
        if (req->opcode == 35u)
            d->from = block;
        else if (req->opcode == 36u)
            d->to = block;
    }
    if (!changes)
        return KW_OK;
    if (req->opcode == 38u) {
        block = d->from;
        n = d->to - d->from + 1u;
    }
    /* Asked here once more, about the place that is on the wire: somebody may have closed it since the subsystem has asked.
     * 서브시스템이 확인한 뒤 다른 쪽이 쓰기를 막았을 수 있어 실제 전송할 위치를 여기서 한 번 더 검사한다. */
    return KW_GUARD_CHECK(LATCH, !kw_guard_latched()) ? kw_guard_write(host, d->area, block, n) : KW_EGUARD;
}

/* ---- the door ----------------------------------------------------------------------------------------------------------
 * 명령 진입점 */
/* The record of a host for the thread that holds its lock; NULL: it does not, or this is no eMMC host. Only the answer "it is mine"
 * matters, and that one only the caller itself can change. A handler that has interrupted that thread is not the thread: it would
 * change the record in the middle of a sequence.
 * 호스트 잠금을 잡은 스레드에 호스트 기록을 돌려준다. 잠금을 잡지 않았거나 eMMC 호스트가 아니면 NULL이다. 자신이 소유한 경우만
 * 중요하며 그 상태는 호출자 자신만 바꿀 수 있다. 스레드를 중단한 핸들러를 해당 스레드로 취급하면 명령 열 도중 기록을 바꿀 수
 * 있으므로 구분한다. */
static inline __attribute__((always_inline)) struct mmc_door *mmc_enter(const struct kw_device *host, const kw_thread_t *me)
{
    const uint32_t row = mmc_row(host);
    const struct kw_mmc_host *h;

    if (row == MMC_ROWS)
        return NULL;
    h = host->data;
    return KW_GUARD_CHECK(MMC_OWNER, !kw_is_in_isr() && h->lock.nest != 0u && h->lock.owner == me) ? &mmc_doors[row] : NULL;
}

static inline __attribute__((always_inline)) void mmc_open(struct mmc_door *d, const kw_thread_t *me)
{
    d->pass = mmc_pass_open((uint32_t)(d - mmc_doors), me);
    kw_barrier();
}

static inline void mmc_close(struct mmc_door *d)
{
    kw_barrier();
    d->pass = 0u;
}

int kw_mmc_owner_request(const struct kw_device *host, struct kw_mmc_req *req)
{
    const uint32_t opcode = req->opcode, rule = opcode < sizeof mmc_rules ? mmc_rules[opcode] : 0u;
    const kw_thread_t *me = kw_thread_self();
    struct mmc_door *d = mmc_enter(host, me);
    int r = d != NULL ? KW_OK : KW_EPERM;

    /* Most commands have no data, no address and nothing to look at.
     * 대부분의 명령은 데이터도 주소도 없어 검사할 것이 없다. */
    if (r == KW_OK && (rule != RULE_SENT || (req->flags & RULE_DATA) != 0u) && !MMC_PLAIN)
        r = mmc_judge(host, d, req, rule);
    if (r != KW_OK) {
        /* The transfer that a CMD23 has announced is given up: the device drops the count with its next command, whatever that is.
         * CMD23으로 예고한 전송을 포기한다. 다음 명령이 무엇이든 장치는 그때 블록 수를 버린다. */
        if (d != NULL)
            d->count = 0u;
        req->err = KW_MMC_ERR_HOST;
        req->resp[0] = 0u;
#if KW_CFG_SIM_BUS
        if (kw_mmc_door_refused != NULL)
            kw_mmc_door_refused(host, req);
#endif
        return r;
    }
    /* What the command changes is not known from here until the host has taken it.
     * 여기서부터 호스트가 명령을 받아들일 때까지는 명령이 무엇을 바꾸는지 알 수 없다. */
    d->count = 0u;
    if (opcode != 13u)
        d->ends = 0u;
    if (opcode == 0u || (opcode == 6u && (req->arg >> 16 & 0xFFu) == MMC_PARTITION_CONFIG))
        d->area = MMC_AREA_UNSURE;
    mmc_open(d, me);
    r = KW_API(host, struct kw_mmc_ops)->request(host, req);
    mmc_close(d);
    if (r != KW_OK)
        return r;
    switch (opcode) {
    case 0u:
        d->area = 0u;
        break;
    case 6u:
        if ((req->arg >> 16 & 0xFFu) == MMC_PARTITION_CONFIG)
            d->area = (uint8_t)(req->arg >> 24 == SET_BITS ? req->arg >> 8 : 0u);
        break;
    case 23u:
        d->count = (uint16_t)req->arg;
        break;
    case 35u:
        d->ends = 1u;
        break;
    case 36u:
        d->ends = 2u;
        break;
    default:
        break;
    }
    return KW_OK;
}

int kw_mmc_owner_set_ios(const struct kw_device *host, const struct kw_mmc_ios *ios)
{
    const kw_thread_t *me = kw_thread_self();
    struct mmc_door *d = mmc_enter(host, me);
    int r;

    if (d == NULL)
        return KW_EPERM;
    if (ios->power == KW_MMC_POWER_OFF)
        d->area = MMC_AREA_UNSURE;
    mmc_open(d, me);
    r = KW_API(host, struct kw_mmc_ops)->set_ios(host, ios);
    mmc_close(d);
    return r;
}

int kw_mmc_owner_hw_reset(const struct kw_device *host)
{
    const kw_thread_t *me = kw_thread_self();
    struct mmc_door *d = mmc_enter(host, me);
    const struct kw_mmc_ops *ops;
    int r;

    if (d == NULL)
        return KW_EPERM;
    ops = KW_API(host, struct kw_mmc_ops);
    if (ops->hw_reset == NULL)
        return KW_ENOTSUP;
    d->area = MMC_AREA_UNSURE;
    mmc_open(d, me);
    r = ops->hw_reset(host);
    mmc_close(d);
    return r;
}
