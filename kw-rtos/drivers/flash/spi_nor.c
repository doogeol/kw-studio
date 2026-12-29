/* Driver spi_nor: SPI NOR flash chips with 3 address bytes, up to 16 MiB. What the makers do differently is data
 * (spi_nor_parts.c).
 *
 * Rules that the code below keeps:
 *   - The lock of the bus is held from the first command of a piece to the end of its wait: a write enable and its command, a
 *     change of a status register from the read to the read-back, the OTP mode of Macronix from entry to exit.
 *   - Except for the wait of an erase, which lasts long: the bus is free meanwhile for the other chip and the other devices,
 *     and is taken for one look at the status now and then. The chip is marked in the state byte (NOR_ST_ERASE). The mark has
 *     no owner: whoever finds the chip ready removes it, so a thread that is killed in the wait leaves nothing behind.
 *   - Between two pieces of a long program or erase the bus is free for others. Whatever was known before is asked again
 *     afterwards: state of the device, chip busy, protection.
 *   - A protected address is found out before anything is sent. Many chips ignore such a command without a sign.
 *   - Status registers have one writer, nor_sr_set(). Some of their bits can be set once in the life of the chip.
 *   - No mode is entered that outlives a command, except the OTP mode: whoever starts after a reset of the CPU finds a chip
 *     that understands the plain commands.
 *   - An address passes checks that share nothing (kw/guard.h): nor_ask() and its like look at what the caller said, against
 *     the plain size; nor_issue() looks at the command that leaves, against the sealed size and the rules of the command.
 *     Every command with an address goes through nor_addr_io() or nor_begin(), and they through nor_issue().
 * spi_nor는 3바이트 주소를 쓰는 최대 16 MiB SPI NOR 플래시 칩의 드라이버다. 제조사마다 다른 부분은 데이터로
 * 둔다(spi_nor_parts.c). 아래 코드는 다음 규칙을 지킨다. 작업 조각의 첫 명령부터 대기 종료까지 버스 잠금을 잡는다. 쓰기 허용과
 * 해당 명령, 상태 레지스터 변경을 위한 읽기부터 재확인까지, Macronix OTP 모드 진입부터 종료까지가 해당한다. 단, 오래 걸리는
 * 지우기 대기 중에는 다른 칩이나 장치가 버스를 쓰도록 풀고 가끔 상태를 확인할 때만 잡는다. 상태 바이트에 칩이 지우는 중임을
 * 표시한다(NOR_ST_ERASE). 표시에는 소유자가 없고 칩이 준비된 것을 확인한 쪽이 지우므로 대기 중 스레드가 강제 종료돼도 남는
 * 것이 없다. 긴 기록이나 지우기를 조각으로 나눌 때 조각 사이에 다른 쪽도 버스를 쓸 수 있다. 이후 장치 상태, 칩 사용 중 여부,
 * 보호 상태 등 앞서 확인한 것을 모두 다시 묻는다. 보호된 주소는 명령을 보내기 전에 알아낸다. 많은 칩이 이런 명령을 아무 표시
 * 없이 무시하기 때문이다. 상태 레지스터는 nor_sr_set()만 쓴다. 일부 비트는 칩 수명 동안 한 번만 설정할 수 있다. OTP 모드를
 * 제외하면 명령이 끝난 뒤에도 유지되는 모드에는 진입하지 않는다. CPU 리셋 뒤 시작하는 코드가 일반 명령을 쓸 수 있어야 한다.
 * 주소는 서로 독립적인 검사(kw/guard.h)를 거친다. nor_ask() 등은 호출자의 요청을 일반 크기 값과 대조하고 nor_issue()는 전송할
 * 명령을 무결성 검사용 크기 및 명령 규칙과 대조한다. 주소를 포함한 모든 명령은 nor_addr_io() 또는 nor_begin()을 거쳐
 * nor_issue()로 간다. */
#include <string.h>
#include "flash/spi_nor.h"
#include "flash/spi_nor_parts.h"
#include <kw/drivers/flash.h>
#include <kw/dtcfg/spi_nor.h>
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include "spi/spi_owner.h"
#ifndef KW_MODULE_BUILD
#include "devicetree_generated.h"           /* KW_DT_SLOT<n>_*: where the boot slots are
                                             * KW_DT_SLOT<n>_*는 부팅 slot의 위치다. */
#endif

typedef const struct kw_device *nor_dev_t;

static struct spi_nor_data *nor_data(nor_dev_t dev) { return dev->data; }
static const struct spi_nor_cfg *nor_cfg(nor_dev_t dev) { return dev->cfg; }

/* ---- one command ----------------------------------------------------------------------------------
 * 명령 하나 */
/* A command as one number: opcode, address bytes, dummy clocks, KW_SPI_MEM_*.
 * 명령을 연산 코드, 주소 바이트 수, 더미 클록 수, KW_SPI_MEM_*를 담은 숫자 하나로 표현한다. */
#define NOR_CMD(op, addr_len, dummy, flags) \
    ((uint32_t)(op) | (uint32_t)(addr_len) << 8 | (uint32_t)(dummy) << 16 | (uint32_t)(flags) << 24)
#define NOR_OUT     ((uint32_t)KW_SPI_MEM_OUT << 24)
#define NOR_CHECK   ((uint32_t)KW_SPI_MEM_CHECK << 24)
/* Or-ed to it, for nor_issue() alone. 1 << lg bytes: with data the piece that the command must not leave, without data what
 * it changes as a whole. A command without this only touches the bytes of its data.
 * nor_issue() 전용으로 이 값과 OR한다. 1 << lg바이트는 데이터가 있으면 명령이 벗어나면 안 되는 조각의 크기, 없으면 명령이
 * 통째로 바꾸는 크기다. 이 값이 없는 명령은 데이터 바이트만 건드린다. */
#define NOR_UNIT(lg) ((uint32_t)(lg) << 11)
#define NOR_USER    31u                     /* as lg: a command of the user that may change something. It says itself how much
                                             * lg 자리에 쓴다. 무언가를 바꿀 수 있는 사용자 명령이며 크기는 명령 자체가
                                             * 지정한다. */
#define NOR_IN_SEC  0x80000000u             /* its address is one of the security registers, not of the array
                                             * 배열 주소가 아닌 보안 레지스터 하나의 주소다. */
#define NOR_ADDR(cmd) ((cmd) >> 8 & 7u)     /* its address bytes / 해당 명령의 주소 바이트 수 */

/* For nor_io(), nor_addr_io() and nor_begin() only.
 * nor_io(), nor_addr_io(), nor_begin() 전용이다. */
static int nor_raw(nor_dev_t dev, uint32_t cmd, uint32_t addr, void *data, uint32_t len)
{
    struct kw_spi_mem_op op;

    op.opcode = (uint8_t)cmd;
    op.addr_len = (uint8_t)NOR_ADDR(cmd);
    op.dummy = (uint8_t)(cmd >> 16);
    op.flags = (uint8_t)((cmd & ~NOR_IN_SEC) >> 24);
    op.addr = addr;
    op.data = data;
    op.len = len;
    return kw_spi_mem_owner(dev, &nor_data(dev)->spi, &op);     /* the bus API refuses the chip select of a flash
                                                                 * 버스 API는 플래시의 칩 선택을 거부한다. */
}

/* A command without an address.
 * 주소 없는 명령이다. */
static int nor_io(nor_dev_t dev, uint32_t cmd, void *data, uint32_t len) { return nor_raw(dev, cmd, 0u, data, len); }

static int nor_cmd(nor_dev_t dev, uint32_t op) { return nor_io(dev, op, NULL, 0u); }
static int nor_get(nor_dev_t dev, uint32_t op, uint8_t *v, uint32_t n) { return nor_io(dev, op, v, n); }

static uint32_t nor_pause(nor_dev_t dev, uint32_t us)
{
    (void)dev;
    kw_drv_sleep(us);
    return us;
}

static void nor_delay(nor_dev_t dev, uint32_t us) { (void)nor_pause(dev, us); }

static uint8_t *nor_state(nor_dev_t dev) { return &nor_data(dev)->state; }

#include "spi_nor_cmd.h"

#define NOR_OP_RDSR2    0x35u               /* status register 2; NOT on Macronix, where it switches the chip to four lines
                                             * 상태 레지스터 2다. Macronix에서는 칩을 4라인 모드로 바꾸므로 쓰지 않는다. */
#define NOR_OP_RDSR3    0x15u               /* status register 3; Macronix: the configuration register
                                             * 상태 레지스터 3이다. Macronix에서는 설정 레지스터다. */
#define NOR_OP_WRSR     0x01u               /* write status register 1, and more with more bytes
                                             * 상태 레지스터 1에 쓴다. 바이트를 더 보내면 뒤의 레지스터에도 쓴다. */
#define NOR_OP_WRSR2    0x31u               /* P25Q16H: the third register / P25Q16H의 세 번째 레지스터 */
#define NOR_OP_WRSR3    0x11u
#define NOR_OP_WREN_VOL 0x50u               /* write enable for a volatile status write / 휘발성 상태 쓰기를 허용한다. */
#define NOR_OP_RDSCUR   0x2Bu               /* Macronix: security register / Macronix 보안 레지스터 */
#define NOR_SCUR_FACT   0x01u                   /* OTP area locked by the factory / 출고 시 잠긴 OTP 영역 */
#define NOR_SCUR_CUST   0x02u                   /* OTP area locked by 2Fh / 2Fh로 잠근 OTP 영역 */
#define NOR_SCUR_FAIL   0x60u                   /* the last program or erase failed / 마지막 기록이나 지우기가 실패했다. */
#define NOR_SCUR_UNITS  0x80u                   /* individual locks, for ever / 개별 잠금이 영구 적용된다. */
#define NOR_OP_ENSO     0xB1u               /* Macronix: enter the OTP mode, where the array is out of reach
                                             * Macronix에서 배열에 접근할 수 없는 OTP 모드에 진입한다. */
#define NOR_OP_EXSO     0xC1u               /* leave it / 해당 모드에서 나온다. */
#define NOR_OP_LOCK_ALL   0x7Eu             /* all individual locks / 모든 개별 잠금 */
#define NOR_OP_UNLOCK_ALL 0x98u

#define NOR_SR1_LOCK    0x80u               /* SRP0, SRWD / SRP0과 SRWD */
#define NOR_SR1_QE_MX   0x40u               /* Macronix / Macronix 부품 */
#define NOR_SR2_LOCK    0x01u               /* SRP1, SRL / SRP1과 SRL */
#define NOR_SR2_QE      0x02u
#define NOR_SR2_FAIL    0x04u
#define NOR_SR3_WPS     0x04u               /* individual locks / 개별 잠금 */
#define NOR_CR_BOTTOM   0x08u               /* Macronix: ranges count from address 0; can be set once
                                             * Macronix에서 범위를 주소 0부터 센다. 한 번만 설정할 수 있다. */

static uint32_t nor_is_mx(const struct spi_nor_family *f) { return (f->sr & NOR_QE_MASK) == NOR_QE_S1B6; }
static uint32_t nor_rule_b(const struct spi_nor_family *f) { return (f->prot & NOR_P_B) != 0u; }

enum { RD_PLAIN, RD_FAST, RD_DUAL, RD_QUAD, RD_QUAD_ADDR };         /* spi_nor_data.rd / spi_nor_data.rd 필드 */

/* Longest times in milliseconds: of the data sheet, or of the node for a chip without an entry.
 * 최대 시간은 밀리초 단위다. 데이터시트 값을 쓰며 항목이 없는 칩은 노드 값을 쓴다. */
#define NOR_MS_CHIP     1000u               /* C7h, where it is used: NOR_M_FASTCE / NOR_M_FASTCE인 경우 사용하는 C7h */

static uint32_t nor_ms_4k(nor_dev_t dev)
{
    uint32_t t = nor_data(dev)->fam->t_4k;

    return t != 0u ? t * 10u : nor_cfg(dev)->erase_ms;
}

/* ---- the last check of an address ------------------------------------------------------------------
 * 주소의 마지막 검사 */
#define NOR_LINES   (KW_SPI_MEM_ADDR_2 | KW_SPI_MEM_ADDR_4)
#define NOR_LOCK    11u                     /* for a lock: the size of no erase, so that none is taken for one
                                             * 잠금용이다. 지우기와 혼동하지 않도록 어떤 지우기 크기와도 다르게 한다. */
/* Commands that change the array or its individual locks, whoever sends them: the address bytes that the chip takes behind the opcode,
 * their lines, log2 of what the command changes. In another form the chip would take a part of the address for data, or data
 * for a part of the address, and work at a place that nobody has judged.
 * 누가 보내든 배열이나 개별 잠금을 바꾸는 명령을 정리한다. 칩이 연산 코드 뒤에 받는 주소 바이트 수, 해당 라인 수, 명령이
 * 변경하는 크기의 log2 값이다. 다른 형식으로 보내면 칩이 주소 일부를 데이터로 보거나 데이터를 주소 일부로 봐서 검사하지 않은
 * 위치에서 동작한다. */
static const uint8_t nor_change[][4] = {
    { 0x02, 3, 0, 8 }, { 0x32, 3, 0, 8 }, { 0xA2, 3, 0, 8 }, { 0x38, 3, KW_SPI_MEM_ADDR_4, 8 },
    { 0x81, 3, 0, 8 }, { 0x20, 3, 0, 12 }, { 0xD7, 3, 0, 12 }, { 0x52, 3, 0, 15 }, { 0xD8, 3, 0, 16 },
    { 0x36, 3, 0, NOR_LOCK }, { 0x39, 3, 0, NOR_LOCK }, { 0xE1, 4, 0, NOR_LOCK },
    { 0x12, 4, 0, 8 }, { 0x34, 4, 0, 8 }, { 0x3E, 4, KW_SPI_MEM_ADDR_4, 8 }, { 0x21, 4, 0, 12 }, { 0x5C, 4, 0, 15 }, { 0xDC, 4, 0, 16 },
};

/* The row of an opcode; NULL: it is not known to change anything.
 * 연산 코드에 해당하는 행이다. 변경을 일으킨다고 알려진 명령이 아니면 NULL이다. */
static __attribute__((noinline)) const uint8_t *nor_changes(uint32_t op)
{
    uint32_t i;

    for (i = 0u; i < sizeof nor_change / sizeof nor_change[0]; i++)
        if (nor_change[i][0] == (uint8_t)op)
            return nor_change[i];
    return NULL;
}

/* 1: this is the form in which the chip takes the opcode, and `kind`, what the sender believes that it changes (log2), is what it
 * does change. An opcode that is not in the table comes from the user only, with its address on one line.
 * 칩이 이 형식으로 연산 코드를 받고 송신자가 예상한 변경 크기 `kind`(log2)가 실제와 같으면 1이다. 테이블에 없는 연산 코드는
 * 사용자만 보낼 수 있고 주소는 한 라인으로 전송한다. */
static __attribute__((noinline)) int nor_form(uint32_t cmd, uint32_t kind)
{
    const uint8_t *row = nor_changes(cmd);
    uint32_t lines = cmd >> 24 & NOR_LINES;

    return row != NULL ? row[1] == NOR_ADDR(cmd) && row[2] == lines && (kind == NOR_USER || row[3] == kind) :
                         kind == NOR_USER && lines == 0u;
}

/* KW_OK if ok, and if the sealed size is what the start of the chip has stored. Else KW_EGUARD, and the trip is recorded.
 * 검사를 통과하고 무결성 검사용 크기가 칩 시작 시 저장한 값과 같으면 KW_OK다. 아니면 KW_EGUARD를 반환하고 보호 기능 작동을
 * 기록한다. */
static __attribute__((noinline)) int nor_judge(nor_dev_t dev, int ok, uint32_t start, uint32_t count)
{
    uint32_t site = KW_GUARD_SITE_SEAL;

    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(&nor_data(dev)->top))) {
        if (KW_GUARD_CHECK(NOR_L4, ok))
            return KW_OK;
        site = KW_GUARD_SITE_NOR;
    }
    return kw_guard_trip(site, start, count);
}

/* Issue check of a command with an address: what it touches is on the chip, or in one security register, and has the form that
 * the command wants. The chip drops the address bits that it does not need: behind its end lies its start.
 * 주소가 있는 명령을 내보내기 직전에 검사한다. 대상이 칩 안이나 보안 레지스터 하나 안에 있고 명령이 요구하는 형식이어야 한다.
 * 칩은 필요 없는 주소 비트를 버리므로 끝을 넘으면 처음으로 돌아간다. */
static __attribute__((noinline)) int nor_issue(nor_dev_t dev, uint32_t cmd, uint32_t addr, uint32_t len)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t kind = cmd >> 11 & 31u, unit = kind != NOR_USER ? 1u << kind : 1u;
    uint32_t otp = (f->sec & NOR_SEC_OTP) != 0u, sec = (cmd & NOR_IN_SEC) != 0u;
    uint32_t touched = len, in = addr, end = d->top.v < SPI_NOR_MAX_SIZE ? d->top.v : SPI_NOR_MAX_SIZE, lg, reg;
    int ok = kind == 0u || sec != 0u || nor_form(cmd, kind);

    if (NOR_ADDR(cmd) == 0u && ok)
        return KW_OK;
    if (unit != 1u) {
        ok &= len != 0u ? len <= unit - (addr & (unit - 1u)) : (addr & (unit - 1u)) == 0u;
        if (len == 0u)
            touched = unit;
    } else if (len == 0u) {
        touched = 1u;                                   /* a command of the user: it has an address, whatever it does there
                                                         * 사용자 명령에는 어떤 동작을 하든 주소가 있다. */
    }
    if (sec != 0u) {
        lg = otp != 0u ? f->sec >> 4 : 12u;
        reg = (addr >> lg) - (f->sec2 & 15u);
        ok &= reg < ((f->sec >> 2) & 3u) && (unit == 1u || reg + 1u == d->sec_now);     /* changed is only the open one
             * 열린 레지스터만 바꾼다. */
        in = addr & ((1u << lg) - 1u);
        end = 1u << (f->sec >> 4);
    }
    /* In the OTP mode the commands of the array change the OTP area, for ever.
     * OTP 모드에서는 배열 명령이 OTP 영역을 영구 변경한다. */
    ok &= ((d->state & NOR_ST_OTP) != 0u) == (sec & otp);
    return nor_judge(dev, ok && kw_span_ok(in, touched, end), addr, touched);
}

static int nor_addr_io(nor_dev_t dev, uint32_t cmd, uint32_t addr, void *data, uint32_t len)
{
    int r = nor_issue(dev, cmd, addr, len);

    return r == KW_OK ? nor_raw(dev, cmd, addr, data, len) : r;
}

/* First step of every operation: a chip that is still at work, or that may still be in the OTP mode, where a read gives the
 * bytes of the OTP area.
 * 모든 연산에서 먼저 칩이 여전히 동작 중인지, 읽으면 OTP 영역 바이트가 나오는 OTP 모드에 남아 있을 수 있는지 확인한다. */
static int nor_ready(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    int r = nor_settle(dev);

    if (r == KW_OK && (d->state & NOR_ST_OTP) != 0u) {
        r = nor_cmd(dev, NOR_OP_EXSO);
        if (r == KW_OK)
            d->state &= (uint8_t)~NOR_ST_OTP;
    }
    return r;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
/* The sign of failure of the last program or erase, if the chip has one: KW_EIO.
 * 칩이 마지막 기록 또는 지우기의 실패 표시를 제공하면 이를 확인한다. 실패 시 KW_EIO다. */
static int nor_verdict(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t v;
    int r = KW_OK;

    if ((f->prot & NOR_P_FAIL2) != 0u) {
        r = nor_get(dev, NOR_OP_RDSR2, &v, 1u);
        if (r == KW_OK && (v & NOR_SR2_FAIL) != 0u)
            r = KW_EIO;
    }
    if ((f->prot & NOR_P_FAILB) != 0u) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        if (r == KW_OK && (v & NOR_SCUR_FAIL) != 0u)
            r = KW_EIO;
    }
    return r;
}

/* The write enable and its command. A chip whose command was refused is not left with an open write enable.
 * 쓰기 허용과 해당 명령을 처리한다. 명령이 거부돼도 쓰기가 허용된 채 남지 않도록 한다. */
static int nor_begin(nor_dev_t dev, uint32_t cmd, uint32_t addr, const void *data, uint32_t len)
{
    int r = nor_issue(dev, cmd, addr, len);

    if (r == KW_OK)
        r = nor_wren(dev);
    return r == KW_OK ? nor_raw(dev, cmd | NOR_OUT, addr, (void *)(uintptr_t)data, len) : r;
}

/* Write enable, one command that changes the chip, the wait with the bus held, and the sign of failure.
 * 쓰기를 허용하고 칩을 바꾸는 명령 하나를 보낸 뒤 버스를 잡고 기다려 실패 표시를 확인한다. */
static int nor_act(nor_dev_t dev, uint32_t cmd, uint32_t addr, const void *data, uint32_t len, uint32_t ms)
{
    int r = nor_begin(dev, cmd, addr, data, len);

    if (r == KW_OK)
        r = nor_wait(dev, ms);
    return r == KW_OK ? nor_verdict(dev) : r;
}

/* ---- an erase that leaves the bus free -------------------------------------------------------------
 * 버스를 풀어 주는 지우기 */
#define NOR_TICK_US     (1000000u / KW_CFG_TICK_HZ)

/* The erase that was marked has ended with r, or nobody waits for its end any more.
 * 표시해 둔 지우기가 결과 r로 끝났거나 이제 아무도 그 완료를 기다리지 않는다. */
static void nor_erase_ended(nor_dev_t dev, int r)
{
    struct spi_nor_data *d = nor_data(dev);

    d->state &= (uint8_t)~NOR_ST_ERASE;
    d->failed = (uint8_t)((uint32_t)d->failed << 1 | (r != KW_OK));
    d->ended++;
}

/* One look at a chip that is marked. *busy = 1: it still works. Else the mark is gone and the result is recorded for the thread
 * that began the erase. Returns an error of the bus, with the mark left as it was.
 * 표시된 칩을 한 번 확인한다. *busy = 1이면 아직 동작 중이다. 아니면 표시를 지우고 지우기를 시작한 스레드를 위해 결과를
 * 기록한다. 버스 오류면 표시를 그대로 두고 오류를 반환한다. */
static int nor_erase_look(nor_dev_t dev, uint32_t *busy)
{
    uint8_t sr;
    int r = nor_get(dev, NOR_OP_RDSR, &sr, 1u);

    *busy = r == KW_OK && (sr & NOR_SR_WIP) != 0u;
    if (r != KW_OK || *busy != 0u)
        return r;
    nor_data(dev)->state &= (uint8_t)~NOR_ST_BUSY;
    nor_erase_ended(dev, nor_verdict(dev));
    return KW_OK;
}

/* Longest time in milliseconds that somebody else waits for one erase command of this chip: ten times that of its slowest command.
 * 다른 호출자가 이 칩의 지우기 명령 한 번을 기다리는 최대 시간이다. 가장 느린 명령의 10배이며 밀리초 단위다. */
static uint32_t nor_patience(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t ms = (f->misc & NOR_M_FASTCE) != 0u ? NOR_MS_CHIP : 0u;

    if (ms < f->t_64k * 100u)
        ms = f->t_64k * 100u;
    if (ms < nor_ms_4k(dev))
        ms = nor_ms_4k(dev);
    return 10u * ms;
}
#endif

/* Takes the bus for an operation on this chip, when no erase runs on it and the device is ready. *held = 1: the caller has to
 * release the bus, also after an error; 0: the bus could not be locked.
 * 이 칩에서 진행 중인 지우기가 없고 장치가 준비되면 작업용으로 버스를 잡는다. *held = 1이면 오류가 나도 호출자가 버스를 풀어야
 * 한다. 0이면 잠그지 못했다. */
static int nor_enter(nor_dev_t dev, uint32_t *held)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
#if !KW_CFG_SPI_NOR_READ_ONLY
    struct spi_nor_data *d = nor_data(dev);
    uint32_t waited = 0u, busy;
    uint32_t which = 0u;
#endif
    int r;

    for (;;) {
        r = kw_spi_lock(bus);
        *held = r == KW_OK;
        if (r != KW_OK)
            return r;
        if (!kw_dev_is_ready(dev))
            return KW_ENODEV;
#if !KW_CFG_SPI_NOR_READ_ONLY
        if ((d->state & NOR_ST_ERASE) != 0u) {
            r = nor_erase_look(dev, &busy);
            if (r != KW_OK)
                return r;
            if (busy != 0u) {
                if (which != d->begun) {                        /* another erase than the one before: it has its own time
                                                                 * 앞의 지우기와 다른 작업이므로 시간을 따로 잰다. */
                    which = d->begun;
                    waited = 0u;
                }
                if (waited >= nor_patience(dev) * 1000u) {
                    nor_erase_ended(dev, KW_ETIMEOUT);          /* NOR_ST_BUSY stays: the next one looks once and gives up
                                                                 * NOR_ST_BUSY를 유지한다. 다음 호출자는 한 번 보고 포기한다. */
                    return KW_ETIMEOUT;
                }
                d->state |= NOR_ST_ASKED;
                if (kw_drv_can_block()) {
                    kw_spi_unlock(bus);
                    waited += nor_pause(dev, NOR_TICK_US);
                } else {
                    waited += nor_pause(dev, 100u);             /* the thread of the erase cannot run either
                                                                 * 지우는 스레드도 실행할 수 없다. */
                    kw_spi_unlock(bus);
                }
                continue;
            }
        }
#endif
        return nor_ready(dev);
    }
}

/* ---- status registers -----------------------------------------------------------------------------
 * 상태 레지스터 */
/* Registers 1 to 3 as the chip shows them, without the bits that only report something. For nor_sr_read().
 * 칩에서 읽은 레지스터 1~3에서 상태 보고 전용 비트를 제외한다. nor_sr_read()용이다. */
static int nor_sr_once(nor_dev_t dev, uint8_t s[3])
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    int r = nor_get(dev, NOR_OP_RDSR, &s[0], 1u);

    if (r != KW_OK)
        return r;
    s[0] &= (uint8_t)~(NOR_SR_WIP | NOR_SR_WEL);
    s[1] = s[2] = 0u;
    if (f->prot == 0u && (f->sr & NOR_QE_MASK) == NOR_QE_NONE)
        return KW_OK;                                   /* nothing is known about another register
                                                         * 다른 레지스터에 대해서는 알려진 것이 없다. */
    if (nor_is_mx(f)) {
        /* Use the two remaining bytes directly. Some parts return padding instead of CR2.
         * 남은 두 바이트에 직접 읽는다. CR2가 없는 부품은 두 번째 바이트를 쓰지 않는다. */
        r = nor_get(dev, NOR_OP_RDSR3, &s[1], 2u);
        if ((f->sr & NOR_R3_MASK) != NOR_R3_CR2)
            s[2] = 0u;
        return r;
    }
    r = nor_get(dev, NOR_OP_RDSR2, &s[1], 1u);
    s[1] &= f->sec2 >> 4 == 2u ? 0x7Fu : 0x7Bu;         /* suspended; and the sign of failure, which is a lock bit on GD25Q16E
                                                         * 중지 상태와 실패 표시다. 실패 표시는 GD25Q16E에서 잠금 비트다. */
    if (r == KW_OK && (f->sr & NOR_R3_MASK) != 0u)
        r = nor_get(dev, NOR_OP_RDSR3, &s[2], 1u);
    return r;
}

/* The same, read twice: these bits decide which address is protected and what is written into the registers, some of it for
 * ever. KW_EIO: the two reads differ.
 * 같은 값을 두 번 읽는다. 이 비트들이 보호할 주소와 레지스터에 쓸 값을 결정하며 일부는 영구적이다. 두 값이 다르면 KW_EIO다. */
static int nor_sr_read(nor_dev_t dev, uint8_t s[3])
{
    uint8_t again[3];
    uint32_t i;

    for (i = 0u; i < 2u; i++) {
        int r = nor_sr_once(dev, i == 0u ? s : again);

        if (r != KW_OK)
            return r;
    }
    return memcmp(again, s, 3u) == 0 ? KW_OK : KW_EIO;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_sr_write(nor_dev_t dev, uint32_t wren, uint32_t op, const uint8_t *v, uint32_t n)
{
    int r = wren == NOR_OP_WREN_VOL ? nor_cmd(dev, wren) : nor_wren(dev);

    if (r == KW_OK)
        r = nor_io(dev, op | NOR_OUT, (void *)(uintptr_t)v, n);
    return r == KW_OK ? nor_wait(dev, nor_data(dev)->fam->t_w) : r;
}

/* In spi_nor_data.unsure: a write of register 1 that clears bits of register 2 on some chips was not followed by the repair of
 * register 2: the quad enable bit may be off. Data go over one line until a change of the registers succeeds.
 * spi_nor_data.unsure에서 사용한다. 일부 칩은 레지스터 1에 쓰면 레지스터 2의 비트가 지워진다. 이후 레지스터 2를 복구하지
 * 못했으므로 쿼드 활성화 비트가 꺼졌을 수 있다. 레지스터 변경에 성공할 때까지 한 라인으로 데이터를 보낸다. */
#define NOR_UNSURE_QE   0x80u
#define NOR_UNSURE_R2   (NOR_UNSURE_QE | 2u)

/* After a stored write that nobody has read back the chip may hold the new value. The one-time and lock bits that this write
 * was to change, and no others, are taken from now[], which two reads agree on.
 * 비휘발성 쓰기 뒤 다시 읽어 확인하지 않았다면 칩에 새 값이 들어 있을 수 있다. 이번 쓰기가 변경하려 한 일회성 비트와 잠금
 * 비트만 두 번 읽은 값이 일치하는 now[]에서 가져온다. */
static void nor_sr_learn(struct spi_nor_data *d, const uint8_t now[3])
{
    uint32_t i;

    if (d->unsure == 0u)
        return;
    for (i = 0u; i < 2u; i++)
        d->st[i] = (uint8_t)((d->st[i] & ~d->asked[i]) | (now[i] & d->asked[i]));
    if ((d->asked[1] & now[1] & NOR_SR2_LOCK) != 0u) {  /* the last write of a seal: all the others had been read back
                                                         * 잠금 설정의 마지막 쓰기다. 그 외에는 모두 다시 읽어 확인했다. */
        d->unsure &= NOR_UNSURE_QE;
        d->asked[0] = d->asked[1] = 0u;
    }
}

/* Writes the registers whose value is not the one of want[], then reads all back. For nor_sr_set() only. now: what the chip
 * shows, before and after. wren: NOR_OP_WREN stores, NOR_OP_WREN_VOL does not. once: the one-time and lock bits that may
 * rise, register 1 | register 2 << 8.
 * want[]와 값이 다른 레지스터에 쓴 뒤 모두 다시 읽는다. nor_sr_set() 전용이다. now는 전후에 칩이 보여 주는 값이다. wren이
 * NOR_OP_WREN이면 영구 저장하고 NOR_OP_WREN_VOL이면 그러지 않는다. once는 1로 바뀔 수 있는 일회성 비트와 잠금 비트로 레지스터
 * 1 | 레지스터 2 << 8이다. */
static int nor_sr_put(nor_dev_t dev, uint8_t now[3], const uint8_t want[3], uint32_t wren, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t kind = f->sr & NOR_QE_MASK, r3 = f->sr & NOR_R3_MASK, i;
    uint8_t change[3];
    int r = KW_OK;

    if ((d->unsure & NOR_UNSURE_R2) != 0u)
        once |= (uint32_t)d->st[1] << 8;                /* bits that had been set, and that a write may have cleared
                                                         * 이전에 설정됐지만 쓰기 동작으로 지워졌을 수 있는 비트 */
    if ((want[0] & ~now[0] & f->guard[0] & ~once & 0xFFu) != 0u || (want[1] & ~now[1] & f->guard[1] & ~(once >> 8) & 0xFFu) != 0u)
        return KW_EPERM;
    if (kind != NOR_QE_S1B6 && (now[1] & NOR_SR2_LOCK) != 0u)
        return KW_EPROT;
    /* To store a value the write is needed also where the chip shows it already, if only as a volatile setting.
     * 휘발성 설정으로 이미 원하는 값이 보이더라도 영구 저장하려면 써야 한다. */
    for (i = 0u; i < 3u; i++)
        change[i] = want[i] != now[i] || (wren == NOR_OP_WREN && (want[i] != d->st[i] || (d->unsure >> i & 1u) != 0u));
    if (wren == NOR_OP_WREN) {                          /* from here until nor_sr_set() has the read-back
                                                         * 여기서부터 nor_sr_set()이 다시 읽은 값을 받을 때까지 */
        d->unsure |= (uint8_t)(change[0] | change[1] << 1 | change[2] << 2);
        if (kind != NOR_QE_S1B6)
            d->unsure |= (uint8_t)(change[0] << 1);     /* 01h writes register 2 as well, or clears bits of it
                                                         * 01h는 레지스터 2에도 쓰거나 그 비트를 지운다. */
        for (i = 0u; i < 2u; i++)
            d->asked[i] |= (uint8_t)((want[i] ^ d->st[i]) & f->guard[i]);
    }
    if (kind == NOR_QE_31H) {
        if (change[0] != 0u) {
            d->unsure |= NOR_UNSURE_QE;
            r = nor_sr_write(dev, wren, NOR_OP_WRSR, &want[0], 1u);
            if (r == KW_OK)
                r = nor_sr_read(dev, now);              /* some chips clear bits of register 2 with that write
                                                         * 일부 칩은 이 쓰기로 레지스터 2의 비트를 지운다. */
            change[1] |= want[1] != now[1];
        }
        if (r == KW_OK && change[1] != 0u)
            r = nor_sr_write(dev, wren, NOR_OP_WRSR2, &want[1], 1u);
    } else if (change[0] != 0u || change[1] != 0u || (r3 == NOR_R3_CR2 && change[2] != 0u)) {
        /* Macronix gets the second byte only when a bit of it changes: it holds the bottom bit, which can be set once.
         * Macronix의 두 번째 바이트에는 한 번만 설정할 수 있는 bottom 비트가 있으므로 그 바이트의 비트가 바뀔 때만 보낸다. */
        i = kind == NOR_QE_01W ? 2u : r3 == NOR_R3_CR2 && change[2] != 0u ? 3u : change[1] != 0u ? 2u : 1u;
        r = nor_sr_write(dev, wren, NOR_OP_WRSR, want, i);
    }
    if (r == KW_OK && change[2] != 0u && r3 != NOR_R3_CR2)
        r = nor_sr_write(dev, wren, r3 == NOR_R3_11H ? NOR_OP_WRSR3 : NOR_OP_WRSR2, &want[2], 1u);
    if (r == KW_OK)
        r = nor_sr_read(dev, now);
    if (r != KW_OK || memcmp(now, want, 3u) == 0)
        return r;
    return (now[0] & NOR_SR1_LOCK) != 0u ? KW_EPROT : KW_EIO;       /* the pin WP# may hold them
         * WP# 핀이 변경을 막을 수 있다. */
}

/* THE ONLY WAY to a status register, by nor_sr_set() below: changes the bits m[] to v[]. stored: 0 until the next reset, else
 * for good. once: as above.
 *
 * What is stored is made from the stored values, never from what the chip shows: a volatile setting would become permanent.
 * Such a setting of other bits is put back afterwards. One-time and lock bits must read as remembered: a bit that is read
 * as 1 without being it would be written back, for ever.
 *
 * KW_OK for a stored change means that the write was read back, now or earlier: behind a write that failed the registers are
 * written again, whatever they show, so that a repeated and an opposite call both do what they say.
 * 상태 레지스터는 아래 nor_sr_set()을 통해서만 변경한다. m[]에 해당하는 비트를 v[]로 바꾼다. stored가 0이면 다음 리셋까지, 그
 * 외에는 영구 적용한다. once는 위와 같다. 현재 칩이 보여 주는 값으로 영구 저장하면 휘발성 설정까지 영구화되므로 기존에 저장한
 * 값으로만 새 저장값을 만든다. 다른 비트의 휘발성 설정은 나중에 복원한다. 일회성 비트와 잠금 비트는 기억한 값과 일치해야 한다.
 * 실제로 0인 비트가 1로 읽히면 그대로 다시 써 영구 설정하게 된다. 영구 변경에서 KW_OK는 지금 또는 앞서 다시 읽어 쓰기를
 * 확인했다는 뜻이다. 쓰기가 실패한 뒤에는 현재 보이는 값과 관계없이 다시 써서 같은 요청을 반복하거나 반대로 요청해도 의도대로
 * 동작하게 한다. */
static int nor_sr_change(nor_dev_t dev, const uint8_t m[3], const uint8_t v[3], uint32_t stored, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    const uint8_t *guard = d->fam->guard;
    uint8_t now[3], view[3], keep[3], other;
    uint32_t i;
    int r = nor_sr_read(dev, now);

    if (r != KW_OK)
        return r;
    nor_sr_learn(d, now);
    other = (uint8_t)((now[1] ^ d->st[1]) & guard[1]);
    if ((d->unsure & NOR_UNSURE_R2) != 0u)
        other &= now[1];                                /* a bit that a write has cleared is set again below
                                                         * 쓰기 때문에 지워진 비트는 아래에서 다시 켠다. */
    if ((((now[0] ^ d->st[0]) & guard[0]) | other) != 0u)
        return KW_EIO;
    for (i = 0u; i < 3u; i++) {
        view[i] = (uint8_t)(((now[i] | (i == 1u ? d->st[1] & guard[1] : 0u)) & ~m[i]) | v[i]);
        keep[i] = (uint8_t)((d->st[i] & ~m[i]) | v[i]);
    }
    if (stored != 0u && (d->unsure != 0u || memcmp(keep, d->st, 3u) != 0)) {
        r = nor_sr_put(dev, now, keep, NOR_OP_WREN, once);
        if (r != KW_OK)
            return r;
        memcpy(d->st, keep, 3u);
        d->unsure &= NOR_UNSURE_QE;
        d->asked[0] = d->asked[1] = 0u;
    }
    if (memcmp(view, now, 3u) == 0)
        return KW_OK;
    return (d->fam->prot & NOR_P_VOL) != 0u ? nor_sr_put(dev, now, view, NOR_OP_WREN_VOL, 0u) : KW_EIO;
}

static void nor_choose(nor_dev_t dev);                  /* below: the commands, by what the registers say
                                                         * 아래에서는 레지스터 값에 따라 명령을 고른다. */

static int nor_sr_set(nor_dev_t dev, const uint8_t m[3], const uint8_t v[3], uint32_t stored, uint32_t once)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t slow = d->unsure & NOR_UNSURE_QE;
    int r = nor_sr_change(dev, m, v, stored, once);

    if (r == KW_OK) {                                   /* the registers show what they should, quad enable included
                                                         * 쿼드 활성화를 포함해 레지스터 값이 모두 기대한 대로다. */
        d->unsure &= (uint8_t)~NOR_UNSURE_QE;
        if (slow != 0u)
            nor_choose(dev);
    } else if ((d->unsure & NOR_UNSURE_QE) != 0u) {
        d->rd = RD_FAST;
        d->wr = 0u;
    }
    return r;
}
#endif

/* ---- what is protected ----------------------------------------------------------------------------
 * 보호 대상 */
/* The protection field of the registers as a code of spi_nor_parts.h.
 * 레지스터의 보호 필드를 spi_nor_parts.h의 코드로 나타낸다. */
static uint32_t nor_code(const struct spi_nor_family *f, const uint8_t s[3])
{
    if (nor_rule_b(f))
        return ((s[0] >> 2) & 15u) | ((s[1] & NOR_CR_BOTTOM) != 0u ? NOR_C_BOTTOM : 0u);
    return ((s[0] >> 2) & 7u) | ((s[0] >> 1) & (NOR_C_BOTTOM | NOR_C_4K)) | (s[1] & NOR_C_CMP);
}

/* *units = 1: the individual locks are in force, 0: the range.
 * *units = 1이면 개별 잠금, 0이면 범위 보호가 적용된다. */
static int nor_scheme(nor_dev_t dev, const uint8_t s[3], uint32_t *units)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t v = 0u;
    int r = KW_OK;

    if (f->units == NOR_U_DPB) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        *units = (v & NOR_SCUR_UNITS) != 0u;
    } else {
        *units = f->units == NOR_U_WPS && (s[2] & NOR_SR3_WPS) != 0u;
    }
    return r;
}

/* Size of the unit with an individual lock that holds this address.
 * 이 주소를 포함하는 개별 잠금 단위의 크기다. */
static uint32_t nor_unit(uint32_t size, uint32_t addr)
{
    return addr < 0x10000u || addr >= size - 0x10000u ? 0x1000u : 0x10000u;
}

static int nor_unit_get(nor_dev_t dev, uint32_t addr, uint32_t *locked)
{
    uint8_t v = 0u;
    int r = nor_addr_io(dev, nor_data(dev)->fam->units == NOR_U_DPB ? NOR_CMD(0xE0u, 4u, 0u, 0u) : NOR_CMD(0x3Du, 3u, 0u, 0u),
                        addr, &v, 1u);

    *locked = v & 1u;
    return r;
}

/* *hit = 1 if a byte of [off, off + len) is write-protected now.
 * 현재 [off, off + len) 안에 쓰기 보호된 바이트가 하나라도 있으면 *hit = 1이다. */
static int nor_hit(nor_dev_t dev, uint32_t off, uint32_t len, uint32_t *hit)
{
    const struct spi_nor_data *d = nor_data(dev);
    uint32_t units, addr, w[2];
    uint8_t s[3];
    int r;

    *hit = 0u;
    if (d->fam->prot == 0u)
        return KW_OK;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r != KW_OK)
        return r;
    if (units == 0u) {
        spi_nor_bp_range(d->size, nor_rule_b(d->fam), nor_code(d->fam, s), w);
        *hit = (uint32_t)kw_span_meets(off, len, w[0], w[1] - w[0]);
        return KW_OK;
    }
    for (addr = off & ~(nor_unit(d->size, off) - 1u); addr < off + len && *hit == 0u && r == KW_OK; addr += nor_unit(d->size, addr))
        r = nor_unit_get(dev, addr, hit);
    return r;
}

/* Bit n of *locked: security register n is read-only for ever.
 * *locked의 비트 n은 보안 레지스터 n이 영구 읽기 전용임을 나타낸다. */
static int nor_sec_locks(nor_dev_t dev, uint8_t *locked)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t count = (f->sec >> 2) & 3u;
    uint8_t v = 0u;
    int r;

    *locked = 0u;
    if ((f->sec & NOR_SEC_OTP) != 0u) {
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
        if (count == 1u)
            *locked = (v & (NOR_SCUR_CUST | NOR_SCUR_FACT)) != 0u;
        else
            *locked = (uint8_t)(((v & NOR_SCUR_CUST) != 0u ? 1u : 0u) | ((v & NOR_SCUR_FACT) != 0u ? 2u : 0u));
        return r;
    }
    if (count == 0u)
        return KW_OK;
    r = nor_get(dev, NOR_OP_RDSR2, &v, 1u);
    *locked = (uint8_t)((uint32_t)v >> (f->sec2 >> 4) & ((1u << count) - 1u));
    return r;
}

static int nor_protection(nor_dev_t dev, struct kw_flash_prot *p)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t units = 0u, hit = 0u, w[2];
    uint8_t s[3];
    int r;

    if (f->prot == 0u)
        return KW_ENOTSUP;
    if (!kw_span_ok(p->ask.off, p->ask.len, d->size))
        return KW_EINVAL;
    if ((d->state & NOR_ST_SIZE) != 0u)                 /* the ranges of the chip count from a size that nobody knows
                                                         * 칩이 알 수 없는 크기를 기준으로 범위를 센다. */
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r == KW_OK && p->ask.len != 0u)
        r = nor_hit(dev, p->ask.off, p->ask.len, &hit);
    if (r != KW_OK)
        return r;
    w[0] = w[1] = 0u;
    if (units == 0u)
        spi_nor_bp_range(d->size, nor_rule_b(f), nor_code(f, s), w);
    p->range.off = w[0];
    p->range.len = w[1] - w[0];
    p->scheme = units != 0u ? KW_FLASH_SCHEME_UNITS : KW_FLASH_SCHEME_RANGE;
    p->hit = (uint8_t)hit;
    p->sr_lock = KW_FLASH_SR_OPEN;
    if (f->seal != 0u && (s[1] & NOR_SR2_LOCK) != 0u)
        p->sr_lock = (f->seal & NOR_L_PERM) != 0u && (s[0] & NOR_SR1_LOCK) != 0u ? KW_FLASH_SR_PERM : KW_FLASH_SR_POWER;
    else if ((s[0] & NOR_SR1_LOCK) != 0u && (nor_is_mx(f) ? s[0] & NOR_SR1_QE_MX : s[1] & NOR_SR2_QE) == 0u)
        p->sr_lock = KW_FLASH_SR_PIN;
    return nor_sec_locks(dev, &p->sec_locked);
}

/* ---- changing the protection ----------------------------------------------------------------------
 * 보호 설정 변경 */
#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_unit_set(nor_dev_t dev, uint32_t addr, uint32_t lock)
{
    uint8_t v = lock != 0u ? 0xFFu : 0u;
    int r;

    if (nor_data(dev)->fam->units == NOR_U_DPB)
        r = nor_begin(dev, NOR_CMD(0xE1u, 4u, 0u, 0u) | NOR_UNIT(NOR_LOCK), addr, &v, 1u);
    else
        r = nor_begin(dev, NOR_CMD(lock != 0u ? 0x36u : 0x39u, 3u, 0u, 0u) | NOR_UNIT(NOR_LOCK), addr, NULL, 0u);
    return r == KW_OK ? nor_wait(dev, 1u) : r;
}

/* Individual locks. op: 0 exactly the range *q, else KW_FLASH_PROT_ADD or _REMOVE.
 * 개별 잠금이다. op가 0이면 정확히 *q 범위이며 그 외에는 KW_FLASH_PROT_ADD 또는 _REMOVE다. */
static int nor_protect_units(nor_dev_t dev, struct kw_flash_range *q, uint32_t op)
{
    uint32_t size = nor_data(dev)->size, lo = q->off, hi = q->off + q->len, addr, unit;
    uint32_t lock = op != KW_FLASH_PROT_REMOVE, inside = 1u, got;
    int r = KW_OK;

    if (q->len != 0u) {
        lo &= ~(nor_unit(size, lo) - 1u);
        unit = nor_unit(size, hi - 1u);
        hi = (hi + unit - 1u) & ~(unit - 1u);
        if (lo != q->off || hi != q->off + q->len) {
            q->off = lo;
            q->len = hi - lo;
            return KW_ERANGE;
        }
    }
    if (op == 0u) {                                     /* one command for the larger side, then the units of the smaller one
                                                         * 더 큰 쪽을 명령 하나로 처리한 뒤 작은 쪽의 각 단위를 처리한다. */
        inside = q->len <= size / 2u;
        lock = inside;
        r = nor_wren(dev);
        if (r == KW_OK)
            r = nor_cmd(dev, inside != 0u ? NOR_OP_UNLOCK_ALL : NOR_OP_LOCK_ALL);
        if (r == KW_OK)
            r = nor_wait(dev, 1u);
    }
    for (addr = 0u; addr < size && r == KW_OK; addr += nor_unit(size, addr))
        if ((addr >= lo && addr < hi) == (inside != 0u))
            r = nor_unit_set(dev, addr, lock);
    /* Read back: all of them, or those that were changed.
     * 전체 또는 바뀐 항목을 다시 읽어 확인한다. */
    for (addr = 0u; addr < size && r == KW_OK; addr += nor_unit(size, addr)) {
        unit = addr >= lo && addr < hi;
        if (op != 0u && unit == 0u)
            continue;
        r = nor_unit_get(dev, addr, &got);
        if (r == KW_OK && got != (op == KW_FLASH_PROT_REMOVE ? 0u : unit))
            r = KW_EIO;
    }
    return r;
}

static int nor_protect(nor_dev_t dev, struct kw_flash_range *q, uint32_t how)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t base = how & (KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_STORED), op = how & ~base;
    uint32_t rule_b = nor_rule_b(f), units, want, w[2], got[2];
    uint8_t s[3], m[3] = { 0u, 0u, 0u }, v[3] = { 0u, 0u, 0u };
    int r, code;

    if (base == 0u || base == (KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_STORED) || (op & (op - 1u)) != 0u ||
        op > KW_FLASH_PROT_SCHEME_RANGE)
        return KW_EINVAL;
    if (op < KW_FLASH_PROT_SCHEME_UNITS && (q == NULL || !kw_span_ok(q->off, q->len, d->size)))
        return KW_EINVAL;
    if (f->prot == 0u)
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r == KW_OK)
        r = nor_scheme(dev, s, &units);
    if (r != KW_OK)
        return r;

    if (op >= KW_FLASH_PROT_SCHEME_UNITS) {
        want = op == KW_FLASH_PROT_SCHEME_UNITS;
        if (f->units == 0u)
            return want != 0u ? KW_ENOTSUP : KW_OK;
        if (f->units == NOR_U_DPB)                      /* switched by a seal, and never back
                                                         * 잠금 설정으로 전환되며 되돌릴 수 없다. */
            return want == units ? KW_OK : want != 0u ? KW_EPERM : KW_ENOTSUP;
        m[2] = NOR_SR3_WPS;
        v[2] = want != 0u ? NOR_SR3_WPS : 0u;
        return nor_sr_set(dev, m, v, base & KW_FLASH_PROT_STORED, 0u);
    }
    if (units != 0u)
        return base == KW_FLASH_PROT_STORED ? KW_ENOTSUP : nor_protect_units(dev, q, op);
    if (op != 0u || (base == KW_FLASH_PROT_VOLATILE && (f->prot & NOR_P_VOL) == 0u))
        return KW_ENOTSUP;

    w[0] = q->len != 0u ? q->off : 0u;
    w[1] = w[0] + q->len;
    /* While the bottom bit of Macronix is 0 the only range that contains [0, x) is the whole chip. Handed back as "the
     * nearest", a caller that tries again would protect everything.
     * Macronix의 bottom 비트가 0이면 [0, x)를 포함하는 범위는 칩 전체뿐이다. 이를 가장 가까운 범위로 돌려주면 재시도한
     * 호출자가 전체를 보호하게 된다. */
    if (rule_b != 0u && (s[1] & NOR_CR_BOTTOM) == 0u && w[0] == 0u && w[1] != 0u && w[1] != d->size)
        return KW_EPERM;
    code = spi_nor_bp_find(d->size, rule_b, (s[1] & NOR_CR_BOTTOM) != 0u ? NOR_C_BOTTOM : 0u, w, got);
    if (code < 0) {
        q->off = got[0];
        q->len = got[1] - got[0];
        return KW_ERANGE;
    }
    spi_nor_bp_range(d->size, rule_b, nor_code(f, d->st), got);
    if (got[0] == w[0] && got[1] == w[1])               /* another code of the same range is stored: no reason to write
                                                         * 같은 범위를 나타내는 다른 코드가 이미 저장돼 있으므로 쓸 필요가
                                                         * 없다. */
        code = (int)nor_code(f, d->st);
    if (rule_b != 0u) {
        m[0] = 0x3Cu;
        v[0] = (uint8_t)((code & 15) << 2);
    } else {
        m[0] = 0x7Cu;
        m[1] = NOR_C_CMP;
        v[0] = (uint8_t)((code & 7) << 2 | (code & (int)(NOR_C_BOTTOM | NOR_C_4K)) << 1);
        v[1] = (uint8_t)(code & (int)NOR_C_CMP);
    }
    return nor_sr_set(dev, m, v, base & KW_FLASH_PROT_STORED, 0u);
}
#endif

/* 1: nothing is written: the board says so, or two sources tell different sizes of the chip.
 * 1이면 아무것도 쓰지 않는다. 보드가 그렇게 지정했거나 두 출처가 알린 칩 크기가 다르다. */
static uint32_t nor_fixed(nor_dev_t dev)
{
    return (nor_cfg(dev)->flags & SPI_NOR_F_RO) != 0u || (nor_data(dev)->state & NOR_ST_SIZE) != 0u;
}

/* ---- the entry check ------------------------------------------------------------------------------
 * 진입 검사 */
/* The operations of the class. In this order: nor_ask() refuses the kinds from OP_PROTECT on for a chip of doubtful size, those
 * from OP_SEAL on behind a trip of a guard, and those from OP_WRITE on for a read-only device.
 * 클래스 연산의 순서에는 의미가 있다. nor_ask()는 크기가 의심스러운 칩에서 OP_PROTECT부터, 보호 기능이 작동한 뒤에는
 * OP_SEAL부터, 읽기 전용 장치에서는 OP_WRITE부터 뒤의 연산을 거부한다. */
enum {
    OP_READ, OP_PROTECTION, OP_UID, OP_SEC_READ, OP_SREG, OP_CMD, OP_PROTECT, OP_SEAL,
    OP_WRITE, OP_ERASE, OP_SEC_UNLOCK, OP_SEC_WRITE, OP_SEC_ERASE
};

/* The part of nor_ask() about calls that may change something.
 * nor_ask() 중 변경을 일으킬 수 있는 호출을 검사하는 부분이다. */
static __attribute__((noinline)) int nor_ask_change(nor_dev_t dev, uint32_t kind, uint32_t a, uint32_t b)
{
    uint32_t sreg = kind == OP_SREG && b > 0xFFu;       /* it changes a status register, and does not only read it
                                                         * 상태 레지스터를 읽기만 하는 것이 아니라 변경한다. */

    if ((kind >= OP_WRITE && nor_fixed(dev) != 0u) ||
        ((kind >= OP_PROTECT || sreg != 0u) && (nor_data(dev)->state & NOR_ST_SIZE) != 0u))
        return KW_EPERM;
    /* What a status register keeps without power is storage as well. A setting that the next reset takes back is not.
     * 전원이 꺼져도 유지되는 상태 레지스터 값도 저장 데이터다. 다음 리셋에 사라질 설정은 해당하지 않는다. */
    if ((kind >= OP_SEAL || (sreg != 0u && (a & KW_FLASH_SREG_VOLATILE) == 0u) ||
         (kind == OP_PROTECT && (a & KW_FLASH_PROT_STORED) != 0u)) && !KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
        return KW_EGUARD;
    return KW_OK;
}

/* Entry check of a device that is ready: sends nothing. nor_op() asks before it takes the bus and behind that, and a write or an erase
 * of several pieces asks again for the rest whenever the bus was free.
 * 준비된 장치의 진입 검사로 아무것도 보내지 않는다. nor_op()는 버스를 잡기 전후에 검사한다. 여러 조각을 쓰거나 지울 때는
 * 버스를 풀었다가 잡을 때마다 남은 부분을 다시 검사한다. */
static int nor_ask(nor_dev_t dev, uint32_t kind, uint32_t a, const void *p, uint32_t b)
{
    const struct spi_nor_data *d = nor_data(dev);
    int r = kind >= OP_SREG ? nor_ask_change(dev, kind, a, b) : KW_OK;

    if (r != KW_OK)
        return r;
    if (kind == OP_READ || kind == OP_WRITE || kind == OP_ERASE) {
        if (!KW_GUARD_CHECK(NOR_L2, b != 0u && kw_span_ok(a, b, d->size) &&
                                    (kind != OP_ERASE || ((a | b) & (d->erase_min - 1u)) == 0u)))
            return KW_EINVAL;
        if (kind != OP_READ && kw_guard_write(dev, 0u, a, b) != KW_OK)
            return KW_EPERM;
    }
    if (kind == OP_READ || kind == OP_WRITE || kind == OP_UID || kind == OP_SEC_READ || kind == OP_SEC_WRITE)
        return kw_span_mem(p, b) &&
               (kind == OP_WRITE || kind == OP_SEC_WRITE || KW_GUARD_CHECK(MEM_M1, kw_guard_dest(p, b))) ? KW_OK : KW_EINVAL;
    return p == NULL && (kind == OP_PROTECTION || kind == OP_SREG || kind == OP_CMD) ? KW_EINVAL : KW_OK;
}

/* ---- the array ------------------------------------------------------------------------------------
 * 플래시 메모리 배열 */
#define QUAD_1144   (KW_SPI_MEM_ADDR_4 | KW_SPI_MEM_DATA_4)
/* Read commands, the better ones behind (spi_nor_data.rd), and the data lines they need.
 * 읽기 명령(spi_nor_data.rd)과 필요한 데이터 라인이다. 더 나은 명령이 뒤에 있다. */
static const uint32_t nor_reads[] = {                   /* RD_* / RD_* 값 */
    NOR_CMD(NOR_OP_READ, 3u, 0u, 0u),
    NOR_CMD(0x0Bu, 3u, 8u, 0u),
    NOR_CMD(0x3Bu, 3u, 8u, KW_SPI_MEM_DATA_2),
    NOR_CMD(0x6Bu, 3u, 8u, KW_SPI_MEM_DATA_4),
    NOR_CMD(0xEBu, 3u, 6u, QUAD_1144),                  /* two of the six clocks are the mode byte: FFh, no mode is entered
                                                         * 6클록 중 2클록은 모드 바이트다. FFh라서 어떤 모드에도 진입하지
                                                         * 않는다. */
};
static const uint8_t nor_read_lines[] = { 1u, 1u, 2u, 4u, 4u };

#if !KW_CFG_SPI_NOR_READ_ONLY
/* Program commands (spi_nor_data.wr).
 * 기록 명령(spi_nor_data.wr) */
static const uint32_t nor_writes[] = {
    NOR_CMD(NOR_OP_PP, 3u, 0u, 0u) | NOR_UNIT(8),
    NOR_CMD(0x32u, 3u, 0u, KW_SPI_MEM_DATA_4) | NOR_UNIT(8),
    NOR_CMD(0x38u, 3u, 0u, QUAD_1144) | NOR_UNIT(8),    /* Macronix / Macronix 부품 */
};
#endif

static int nor_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len)
{
    return nor_addr_io(dev, nor_reads[nor_data(dev)->rd], off, buf, len);
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static uint32_t nor_ms_program(nor_dev_t dev)
{
    uint32_t t = nor_data(dev)->fam->t_pp;

    return t != 0u ? t : nor_cfg(dev)->prog_ms;
}

/* Lets others use the bus and the chip between two pieces, and asks again whether the rest, `len` bytes at `off`, may be written (kind:
 * OP_WRITE, from p, or OP_ERASE): meanwhile a guard may have tripped, somebody may have closed the area, or a resume may have
 * found another chip. *held = 0: the bus could not be locked again, the caller must not unlock it.
 * 두 조각 사이에 다른 쪽이 버스와 칩을 쓰게 한 뒤 남은 범위(`off`부터 `len`바이트)에 쓰기가 가능한지 다시 확인한다. kind는
 * p에서 쓰는 OP_WRITE 또는 OP_ERASE다. 그사이 보호 기능이 작동하거나 영역이 닫히거나 재개 시 다른 칩이 발견될 수 있다. *held =
 * 0이면 버스를 다시 잠그지 못했으므로 호출자가 잠금을 풀면 안 된다. */
static int nor_breathe(nor_dev_t dev, uint32_t kind, uint32_t off, const void *p, uint32_t len, uint32_t *held)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t asked = d->state & NOR_ST_ASKED;
    int r;

    d->state &= (uint8_t)~NOR_ST_ASKED;
    kw_spi_unlock(nor_cfg(dev)->bus);
    if (asked != 0u && kw_drv_can_block())
        (void)nor_pause(dev, 2u * NOR_TICK_US);         /* whoever has asked sleeps, too, up to two ticks: he comes first
                                                         * 먼저 요청한 쪽도 최대 두 틱 잠드므로 그쪽에 우선권을 준다. */
    r = nor_enter(dev, held);
    return r == KW_OK ? nor_ask(dev, kind, off, p, len) : r;
}

/* One erase command. Where the caller can sleep the bus is free while the chip works. *held as nor_breathe(): it is 1 at the
 * start.
 * 지우기 명령 하나다. 호출자가 잠들 수 있으면 칩이 동작하는 동안 버스를 풀어 준다. *held는 nor_breathe()와 같고 시작할 때는
 * 1이다. */
static int nor_erase_piece(nor_dev_t dev, uint32_t cmd, uint32_t addr, uint32_t ms, uint32_t *held)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
    struct spi_nor_data *d = nor_data(dev);
    uint32_t waited = 0u, step = 2000u, busy, later;
    uint32_t mine;
    int r;

    if (!kw_drv_can_block())
        return nor_act(dev, cmd, addr, NULL, 0u, ms);
    r = nor_begin(dev, cmd, addr, NULL, 0u);
    if (r != KW_OK)
        return r;
    d->state = (uint8_t)((d->state | NOR_ST_ERASE) & ~NOR_ST_ASKED);
    mine = ++d->begun;
    for (;;) {
        kw_spi_unlock(bus);
        waited += nor_pause(dev, step);
        if (step < 10000u)
            step += NOR_TICK_US;
        r = kw_spi_lock(bus);
        *held = r == KW_OK;
        if (r != KW_OK)
            return r;                                   /* the mark stays: the next user of the chip finishes the wait
                                                         * 표시를 남긴다. 다음 칩 사용자가 대기를 마친다. */
        later = d->ended - mine;                        /* erases that have ended behind this one; it runs: all ones
                                                         * 이 지우기 뒤에 끝난 지우기 횟수다. 아직 실행 중이면 모든 비트가
                                                         * 1이다. */
        if (later == UINT32_MAX) {
            if (!kw_dev_is_ready(dev))
                return KW_ENODEV;
            r = nor_erase_look(dev, &busy);
            if (r != KW_OK)
                return r;
            if (busy != 0u) {
                if (waited < ms * 1000u)
                    continue;
                nor_erase_ended(dev, KW_ETIMEOUT);
                return KW_ETIMEOUT;
            }
            later = 0u;
        }
        /* With eight or more behind it nobody knows any more how it ended: an error says so.
         * 뒤에 8개 이상이 끝났으면 이 작업의 결과를 더는 알 수 없어 오류로 알린다. */
        return later < 8u && (d->failed >> later & 1u) == 0u ? KW_OK : KW_EIO;
    }
}

static int nor_guard(nor_dev_t dev, uint32_t off, uint32_t len)
{
    uint32_t hit;
    int r = nor_hit(dev, off, len, &hit);

    return r == KW_OK && hit != 0u ? KW_EPROT : r;
}

static int nor_write(nor_dev_t dev, uint32_t off, const uint8_t *src, uint32_t len, uint32_t *held)
{
    uint32_t piece, n;
    /* The whole of it before the first page: what cannot end well does not begin.
     * 첫 페이지 전에 전체를 확인한다. 끝낼 수 없는 작업은 시작하지 않는다. */
    int r = nor_judge(dev, nor_data(dev)->wr < sizeof nor_writes / sizeof nor_writes[0] && kw_span_ok(off, len, nor_data(dev)->top.v),
                      off, len);

    while (len != 0u && r == KW_OK) {
        piece = NOR_SECTOR - (off & (NOR_SECTOR - 1u));     /* what is programmed under one hold of the bus
                                                             * 버스를 한 번 잡고 기록할 양 */
        if (piece > len)
            piece = len;
        r = nor_guard(dev, off, piece);
        len -= piece;
        while (piece != 0u && r == KW_OK) {
            n = NOR_PAGE - (off & (NOR_PAGE - 1u));
            if (n > piece)
                n = piece;
            r = nor_act(dev, nor_writes[nor_data(dev)->wr], off, src, n, nor_ms_program(dev));
            off += n;
            src += n;
            piece -= n;
        }
        if (len != 0u && r == KW_OK)
            r = nor_breathe(dev, OP_WRITE, off, src, len, held);
    }
    return r;
}

static int nor_erase(nor_dev_t dev, uint32_t off, uint32_t len, uint32_t *held)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f;
    uint32_t cmd, n, ms, large, unit = d->erase_min == NOR_PAGE ? NOR_PAGE : NOR_SECTOR;
    int r = nor_judge(dev, ((off | len) & (unit - 1u)) == 0u && kw_span_ok(off, len, d->top.v), off, len);

    while (len != 0u && r == KW_OK) {
        if (d->op_4k == 0u)                             /* here, like the family: a resume between two pieces may find another chip
                                                         * 제품군과 마찬가지로 여기서 확인한다. 두 조각 사이에 재개하면서 다른
                                                         * 칩이 발견될 수 있다. */
            return KW_ENOTSUP;
        f = d->fam;
        large = f->t_64k != 0u;
        cmd = NOR_CMD(d->op_4k, 3u, 0u, 0u) | NOR_UNIT(12);
        n = NOR_SECTOR;
        ms = nor_ms_4k(dev);
        if (len == d->size && (f->misc & NOR_M_FASTCE) != 0u) {
            cmd = NOR_CMD(0xC7u, 0u, 0u, 0u);           /* no address: nor_issue() has nothing to look at
                                                         * 주소가 없어 nor_issue()가 확인할 것이 없다. */
            n = len;
            ms = NOR_MS_CHIP;
            r = nor_judge(dev, off == 0u && len == d->top.v, off, len);
        } else if (large != 0u && (off & 0xFFFFu) == 0u && len >= 0x10000u) {
            cmd = NOR_CMD(0xD8u, 3u, 0u, 0u) | NOR_UNIT(16);
            n = 0x10000u;
            ms = f->t_64k * 100u;
        } else if (large != 0u && (off & 0x7FFFu) == 0u && len >= 0x8000u) {
            cmd = NOR_CMD(0x52u, 3u, 0u, 0u) | NOR_UNIT(15);
            n = 0x8000u;
            ms = f->t_64k * 100u;
        } else if ((off & (NOR_SECTOR - 1u)) != 0u || len < NOR_SECTOR) {
            cmd = NOR_CMD(0x81u, 3u, 0u, 0u) | NOR_UNIT(8);
            n = NOR_PAGE;
        }
        if (r == KW_OK)
            r = nor_guard(dev, off, n);
        if (r == KW_OK)
            r = nor_erase_piece(dev, cmd, off, ms, held);
        off += n;
        len -= n;
        if (len != 0u && r == KW_OK)
            r = nor_breathe(dev, OP_ERASE, off, NULL, len, held);
    }
    return r;
}
#endif

/* ---- security registers and unique ID -------------------------------------------------------------
 * 보안 레지스터와 고유 ID */
enum { SEC_READ, SEC_WRITE, SEC_ERASE };

/* May this be done with the bytes [off, off + len) of the area? open: number + 1 of the register that kw_flash_sec_unlock() has
 * opened for this call, 0: none. KW_EPERM: another one, or more than one register. KW_EPROT: it is locked for ever.
 * 영역의 [off, off + len) 바이트에 이 작업을 해도 되는지 본다. open은 이번 호출을 위해 kw_flash_sec_unlock()이 연 레지스터
 * 번호 + 1이며 없으면 0이다. 다른 레지스터이거나 둘 이상에 걸치면 KW_EPERM, 영구 잠금이면 KW_EPROT다. */
static int nor_sec_ask(nor_dev_t dev, uint32_t what, uint32_t off, uint32_t len, uint32_t open)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t lg = f->sec >> 4, size = 1u << lg, count = (f->sec >> 2) & 3u;

    if (count == 0u || (what == SEC_ERASE && (f->sec & NOR_SEC_OTP) != 0u))
        return KW_ENOTSUP;
    if (!KW_GUARD_CHECK(NOR_L2, len != 0u && kw_span_ok(off, len, count << lg) &&
                                (what != SEC_ERASE || ((off | len) & (size - 1u)) == 0u)))
        return KW_EINVAL;
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (what != SEC_READ) {
        uint8_t locked;
        int r;

        if (!KW_GUARD_CHECK(NOR_SEC, (off >> lg) + 1u == open && len <= size - (off & (size - 1u))))
            return KW_EPERM;
        r = nor_sec_locks(dev, &locked);
        return r == KW_OK && ((uint32_t)locked >> (off >> lg) & 1u) != 0u ? KW_EPROT : r;
    }
#else
    (void)open;
#endif
    return KW_OK;
}

/* Behind nor_sec_ask().
 * nor_sec_ask() 뒤에 호출한다. */
static int nor_sec(nor_dev_t dev, uint32_t what, uint32_t off, uint8_t *buf, uint32_t len, uint32_t *held)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t lg = f->sec >> 4, size = 1u << lg, otp = (f->sec & NOR_SEC_OTP) != 0u, n, addr;
    /* The shifts below cannot wrap, and an erase clears no more than was asked for.
     * 아래 시프트에서 값이 넘치지 않고 요청한 범위보다 더 지워지지 않는다. */
    int r = nor_judge(dev, (what != SEC_ERASE || ((off | len) & (size - 1u)) == 0u) && kw_span_ok(off, len, ((f->sec >> 2) & 3u) << lg),
                      off, len), e;

#if KW_CFG_SPI_NOR_READ_ONLY
    (void)held;
#endif
    if (r == KW_OK && otp != 0u) {
        d->state |= NOR_ST_OTP;                         /* until the way back has been acknowledged by the bus
                                                         * 복귀 명령을 버스가 확인할 때까지 유지한다. */
        r = nor_cmd(dev, NOR_OP_ENSO);
    }
    while (len != 0u && r == KW_OK) {
        n = size - (off & (size - 1u));                 /* the chip wraps inside a register, and a program inside a page
                                                         * 칩은 레지스터 안에서, 기록은 페이지 안에서 처음으로 돌아간다. */
        if (what == SEC_WRITE && n > NOR_PAGE - (off & (NOR_PAGE - 1u)))
            n = NOR_PAGE - (off & (NOR_PAGE - 1u));
        if (n > len)
            n = len;
        addr = otp != 0u ? off : ((f->sec2 & 15u) + (off >> lg)) << 12 | (off & (size - 1u));
#if !KW_CFG_SPI_NOR_READ_ONLY
        if (what == SEC_ERASE)                          /* one register, one command / 레지스터 하나에 명령 하나 */
            r = nor_erase_piece(dev, NOR_CMD(0x44u, 3u, 0u, 0u) | NOR_UNIT(lg) | NOR_IN_SEC, addr, nor_ms_4k(dev), held);
        else if (what == SEC_WRITE)
            r = nor_act(dev, NOR_CMD(otp != 0u ? NOR_OP_PP : 0x42u, 3u, 0u, 0u) | NOR_UNIT(8) | NOR_IN_SEC, addr, buf, n,
                        nor_ms_program(dev));
        else
#endif
            r = nor_addr_io(dev, NOR_CMD(otp != 0u ? 0x0Bu : 0x48u, 3u, 8u, 0u) | NOR_IN_SEC, addr, buf, n);
        off += n;
        len -= n;
        if (what != SEC_ERASE)
            buf += n;
    }
    /* A chip that is still busy ignores the way back: the next operation makes it then.
     * 칩이 아직 동작 중이면 복귀 명령을 무시한다. 이때는 다음 작업이 복귀시킨다. */
    if ((d->state & (NOR_ST_OTP | NOR_ST_BUSY)) == NOR_ST_OTP) {
        e = nor_ready(dev);
        if (r == KW_OK)
            r = e;
    }
    return r;
}

static int nor_sec_do(nor_dev_t dev, uint32_t what, uint32_t off, uint8_t *buf, uint32_t len, uint32_t open, uint32_t *held)
{
    int r = nor_sec_ask(dev, what, off, len, open);

    return r == KW_OK ? nor_sec(dev, what, off, buf, len, held) : r;
}

#if !KW_CFG_SPI_NOR_READ_ONLY
static int nor_sec_unlock(nor_dev_t dev, uint32_t reg, uint32_t key)
{
    struct spi_nor_data *d = nor_data(dev);

    if (reg >= ((d->fam->sec >> 2) & 3u))
        return KW_ENOTSUP;
    if (key != KW_FLASH_SEC_KEY(reg))
        return KW_EINVAL;
    kw_atomic_set(&d->sec_open, reg + 1u);
    return KW_OK;
}
#endif

static int nor_uid(nor_dev_t dev, uint8_t *buf, uint32_t len)
{
    uint32_t n = (nor_data(dev)->fam->misc & 3u) * 8u;

    if (n == 0u)
        return KW_ENOTSUP;
    return len < n ? KW_EINVAL : nor_addr_io(dev, NOR_CMD(0x4Bu, 3u, 8u, 0u), 0u, buf, n);
}

/* ---- locks that a program cannot take back --------------------------------------------------------
 * 프로그램이 되돌릴 수 없는 잠금 */
#if !KW_CFG_SPI_NOR_READ_ONLY
/* KW_EPERM if the lock would freeze a boot slot (partition with kw,index 1 to 4) that is protected: no update would be
 * possible any more. any: the lock protects everything, so a slot is enough.
 * 보호된 부팅 slot(kw,index 1~4인 파티션)의 보호를 잠금으로 고정하면 더는 업데이트할 수 없으므로 KW_EPERM이다. any이면 잠금이
 * 전체를 보호하므로 slot이 하나만 있어도 된다. */
static int nor_slots(nor_dev_t dev, uint32_t any)
{
#if defined(KW_DT_SLOT_UNIT)
#if KW_DT_SLOT_UNIT == 1                                /* the slots are in a flash memory, counted in bytes
                                                         * slot이 플래시 메모리에 있으므로 바이트 단위로 센다. */
    static const uint32_t slots[][2] = {
#ifdef KW_DT_SLOT1_START
        { KW_DT_SLOT1_START, KW_DT_SLOT1_COUNT },
#endif
#ifdef KW_DT_SLOT2_START
        { KW_DT_SLOT2_START, KW_DT_SLOT2_COUNT },
#endif
#ifdef KW_DT_SLOT3_START
        { KW_DT_SLOT3_START, KW_DT_SLOT3_COUNT },
#endif
#ifdef KW_DT_SLOT4_START
        { KW_DT_SLOT4_START, KW_DT_SLOT4_COUNT },
#endif
    };
    uint32_t i, hit = any;
    int r = KW_OK;

    for (i = 0u; i < sizeof slots / sizeof slots[0] && hit == 0u && r == KW_OK; i++)
        if (kw_span_ok(slots[i][0], slots[i][1], nor_data(dev)->size))      /* else: this chip does not hold it
             * 그 외에는 이 칩에 해당 slot이 없다. */
            r = nor_hit(dev, slots[i][0], slots[i][1], &hit);
    return r == KW_OK && hit != 0u ? KW_EPERM : r;
#endif
#endif
    (void)dev;
    (void)any;
    return KW_OK;
}

/* KW_EPERM if the range in force is not the one of kw,protect-at-start. Under a lock of the registers no start could set that
 * one any more, and the device would be gone: until power-off, or for ever. Individual locks are not in these registers.
 * 현재 적용된 범위가 kw,protect-at-start와 다르면 KW_EPERM이다. 레지스터를 잠그면 어느 부팅에서도 그 범위를 설정할 수 없어
 * 전원을 끌 때까지 또는 영구히 장치를 쓸 수 없게 된다. 개별 잠금은 이 레지스터에 없다. */
static int nor_start_range(nor_dev_t dev, const uint8_t s[3])
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    const struct spi_nor_data *d = nor_data(dev);
    uint32_t w[2], lo;

    if (cfg->n_protect != 2u || (d->fam->units == NOR_U_WPS && (s[2] & NOR_SR3_WPS) != 0u))
        return KW_OK;
    lo = cfg->protect[1] != 0u ? cfg->protect[0] : 0u;
    spi_nor_bp_range(d->size, nor_rule_b(d->fam), nor_code(d->fam, s), w);
    return w[0] == lo && w[1] == lo + cfg->protect[1] ? KW_OK : KW_EPERM;
}

/* Status registers read-only until power-off, or for ever. What freezes is what is in force. A volatile setting would end at the
 * next reset of the chip, behind the lock: so the registers are stored as they are first, and the lock is the last write.
 * Not inlined: nor_op() is on the way of every read.
 * 전원을 끌 때까지 또는 영구히 상태 레지스터를 읽기 전용으로 만든다. 현재 적용된 상태를 고정한다. 휘발성 설정은 잠근 뒤 다음
 * 칩 리셋에서 사라지므로 먼저 레지스터를 현재 값으로 저장하고 마지막에 잠금을 쓴다. 모든 읽기가 nor_op()를 거치므로 인라인
 * 처리하지 않는다. */
static int __attribute__((noinline)) nor_seal_sr(nor_dev_t dev, uint32_t for_ever, uint32_t slots_too)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint8_t s[3], m[3], v[3];
    uint32_t i;
    int r;

    if ((f->seal & (for_ever != 0u ? NOR_L_PERM : NOR_L_SRL | NOR_L_SRP)) == 0u)
        return KW_ENOTSUP;
    r = nor_sr_read(dev, s);
    if (r != KW_OK)
        return r;
    nor_sr_learn(nor_data(dev), s);
    if ((s[1] & NOR_SR2_LOCK) != 0u)                    /* locked already: for ever only with the other bit
                                                         * 이미 잠겼다. 다른 비트까지 켜져야 영구 잠금이다. */
        return for_ever == 0u || (s[0] & NOR_SR1_LOCK) != 0u ? KW_OK : KW_EPROT;
    if (slots_too == 0u) {
        r = nor_slots(dev, 0u);
        if (r != KW_OK)
            return r;
    }
    r = nor_start_range(dev, s);
    if (r != KW_OK)
        return r;
    for (i = 0u; i < 3u; i++) {
        m[i] = (uint8_t)~f->guard[i];
        if (i == 2u && f->units == NOR_U_WPS)
            m[i] |= NOR_SR3_WPS;
        v[i] = s[i] & m[i];
    }
    r = nor_sr_set(dev, m, v, 1u, 0u);
    if (r != KW_OK)
        return r;
    memset(m, 0, sizeof m);
    memset(v, 0, sizeof v);
    if ((f->seal & NOR_L_SRL) == 0u) {                  /* two bits: 1, 1 is for ever, so this one settles first
                                                         * 두 비트가 1, 1이면 영구 잠금이므로 이쪽부터 확정한다. */
        m[0] = NOR_SR1_LOCK;
        v[0] = for_ever != 0u ? NOR_SR1_LOCK : 0u;
        r = nor_sr_set(dev, m, v, 1u, v[0]);
        if (r != KW_OK)
            return r;
        m[0] = v[0] = 0u;
    }
    m[1] = v[1] = NOR_SR2_LOCK;
    return nor_sr_set(dev, m, v, 1u, (uint32_t)NOR_SR2_LOCK << 8);
}

static int nor_seal(nor_dev_t dev, uint32_t what, uint32_t key)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t n = what - KW_FLASH_SEAL_SEC(0u), slots_too = key == KW_FLASH_SEAL_KEY_SLOTS(what), op, bit;
    uint8_t m[3] = { 0u, 0u, 0u }, v;
    int r;

    if (what == 0u || (what > KW_FLASH_SEAL_BOTTOM && n > 15u) || (key != KW_FLASH_SEAL_KEY(what) && slots_too == 0u))
        return KW_EINVAL;
    if (what != KW_FLASH_SEAL_SR_POWER && ((nor_cfg(dev)->flags & SPI_NOR_F_PERM) == 0u ||
                                           (nor_cfg(dev)->flags & SPI_NOR_F_RO) != 0u || d->ambiguous != 0u))
        return KW_EPERM;
    if (what <= KW_FLASH_SEAL_SR_PERM)
        return nor_seal_sr(dev, what == KW_FLASH_SEAL_SR_PERM, slots_too);
    if (what == KW_FLASH_SEAL_BOTTOM) {
        if (!nor_rule_b(f))
            return KW_ENOTSUP;
        m[1] = NOR_CR_BOTTOM;
        return nor_sr_set(dev, m, m, 1u, (uint32_t)NOR_CR_BOTTOM << 8);
    }
    if (what == KW_FLASH_SEAL_UNITS) {
        if (f->units != NOR_U_DPB)
            return KW_ENOTSUP;
        op = 0x68u;
        bit = NOR_SCUR_UNITS;
    } else {
        if (n >= ((f->sec >> 2) & 3u))
            return KW_ENOTSUP;
        if ((f->sec & NOR_SEC_REGS) != 0u) {
            m[1] = (uint8_t)(1u << ((f->sec2 >> 4) + n));
            return nor_sr_set(dev, m, m, 1u, (uint32_t)m[1] << 8);
        }
        if (n != 0u)                                    /* the half of the factory / 제조사 쪽 절반 */
            return KW_ENOTSUP;
        op = 0x2Fu;
        bit = NOR_SCUR_CUST;
    }
    r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
    if (r != KW_OK || (v & bit) != 0u)
        return r;
    if (what == KW_FLASH_SEAL_UNITS && slots_too == 0u) {
        r = nor_slots(dev, 1u);
        if (r != KW_OK)
            return r;
    }
    r = nor_wren(dev);
    if (r == KW_OK)
        r = nor_cmd(dev, op);
    if (r == KW_OK)
        r = nor_wait(dev, f->t_w);
    if (r == KW_OK)
        r = nor_get(dev, NOR_OP_RDSCUR, &v, 1u);
    return r == KW_OK && (v & bit) == 0u ? KW_EIO : r;
}
#endif

/* ---- what is left to the user ---------------------------------------------------------------------
 * 사용자에게 허용하는 동작 */
static int nor_sreg(nor_dev_t dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    uint32_t i = (reg & 0xFFu) - 1u, mask = mask_val >> 8;
    uint8_t cr[2];
    int r = KW_OK, e;

    if (i > 2u || (reg & ~(0xFFu | KW_FLASH_SREG_VOLATILE)) != 0u || mask > 0xFFu || (mask_val & ~mask & 0xFFu) != 0u)
        return KW_EINVAL;
    if (f->prot == 0u || (i == 2u && (f->sr & NOR_R3_MASK) == 0u) ||
        ((reg & KW_FLASH_SREG_VOLATILE) != 0u && (f->prot & NOR_P_VOL) == 0u))
        return KW_ENOTSUP;
    if (mask != 0u) {
#if KW_CFG_SPI_NOR_READ_ONLY
        return KW_ENOTSUP;
#else
        uint8_t m[3] = { 0u, 0u, 0u }, v[3] = { 0u, 0u, 0u };

        if ((mask & f->guard[i]) != 0u)
            return KW_EPERM;
        m[i] = (uint8_t)mask;
        v[i] = (uint8_t)mask_val;
        r = nor_sr_set(dev, m, v, (reg & KW_FLASH_SREG_VOLATILE) == 0u, 0u);
#endif
    }
    if (i == 0u) {
        e = nor_get(dev, NOR_OP_RDSR, now, 1u);
    } else if (nor_is_mx(f)) {
        e = nor_get(dev, NOR_OP_RDSR3, cr, 2u);
        *now = cr[i - 1u];
    } else {
        e = nor_get(dev, i == 1u ? NOR_OP_RDSR2 : NOR_OP_RDSR3, now, 1u);
    }
    return r != KW_OK ? r : e;
}

/* Opcodes that kw_flash_cmd() never sends, listed by the board or not: on some maker's chip they change a mode, a volatile
 * protection or a bit that can be set once, or go around nor_sr_set(), around the unlocking of a security register (42h, 44h) or
 * around KW_FLASH_CMD_WREN (06h), or erase the whole chip without an address that could be checked (60h, C7h).
 * 보드 목록과 관계없이 kw_flash_cmd()가 절대 보내지 않는 연산 코드다. 제조사에 따라 모드, 휘발성 보호 또는 한 번만 설정할 수
 * 있는 비트를 바꾸거나 nor_sr_set(), 보안 레지스터 잠금 해제(42h, 44h), KW_FLASH_CMD_WREN(06h)을 우회한다. 검사할 주소 없이 칩
 * 전체를 지우는 명령(60h, C7h)도 있다. */
static const uint8_t nor_never[] = {
    0x01, 0x06, 0x11, 0x2C, 0x2F, 0x31, 0x35, 0x38, 0x42, 0x44, 0x50, 0x60, 0x66, 0x68, 0x77, 0x99, 0xB1, 0xB7, 0xB9, 0xC0, 0xC7,
};

static int nor_user_cmd(nor_dev_t dev, const struct kw_flash_cmd *user)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    const struct kw_flash_cmd c = *user;                /* what is checked is what is sent / 검사한 내용을 그대로 보낸다. */
    const uint8_t *row = nor_changes(c.opcode);
    uint32_t i, ok = 0u, wren = c.flags & KW_FLASH_CMD_WREN, check = c.flags & KW_SPI_MEM_CHECK, size = nor_data(dev)->size;
    uint32_t cmd = NOR_CMD(c.opcode, c.addr_len, c.dummy, c.flags & (KW_SPI_MEM_LINES | KW_SPI_MEM_OUT));
    /* May it change something? Also without the flag: an earlier command may have left a write enable in the chip.
     * 변경을 일으킬 수 있는지 본다. 플래그가 없어도 이전 명령이 칩의 쓰기 허용을 남겼을 수 있다. */
    uint32_t writes = row != NULL || wren != 0u || c.len == 0u || (c.flags & KW_SPI_MEM_OUT) != 0u;
    int r;

    if (nor_data(dev)->fam->prot == 0u)
        return KW_ENOTSUP;
    for (i = 0u; i < 32u; i += 8u)
        ok |= c.opcode != 0u && (cfg->user_ops >> i & 0xFFu) == c.opcode;
    for (i = 0u; i < sizeof nor_never; i++)
        if (nor_never[i] == c.opcode)
            ok = 0u;
    if (ok == 0u || ((row != NULL || wren != 0u) && (KW_CFG_SPI_NOR_READ_ONLY || nor_fixed(dev) != 0u)))
        return KW_EPERM;
    if (writes != 0u) {
        cmd |= NOR_UNIT(NOR_USER);
        if (!KW_GUARD_CHECK(LATCH, !kw_guard_latched()))
            return KW_EGUARD;
        /* An opcode that nobody knows takes its address on one line, as the known ones do that change something.
         * 알 수 없는 연산 코드도 알려진 변경 명령처럼 주소를 한 라인으로 받는다. */
        if (!KW_GUARD_CHECK(NOR_L2, (row == NULL || c.addr_len == row[1]) && (c.flags & NOR_LINES) == (row != NULL ? row[2] : 0u)))
            return KW_EINVAL;
    }
    if (c.addr_len > 4u || (c.len != 0u && check == 0u && !kw_span_mem(c.data, c.len)))
        return KW_EINVAL;
    if (c.len != 0u && check == 0u && (c.flags & KW_SPI_MEM_OUT) == 0u && !KW_GUARD_CHECK(MEM_M1, kw_guard_dest(c.data, c.len)))
        return KW_EINVAL;
    /* A chip ignores the address bits that it does not need: behind its end lies its start.
     * 칩은 필요 없는 주소 비트를 무시하므로 끝을 넘으면 처음으로 돌아간다. */
    if (!KW_GUARD_CHECK(NOR_L2, c.addr_len == 0u || (c.addr < size && kw_span_ok(c.addr, c.len, size))))
        return KW_EINVAL;
    /* What else than a read the command does is not known: at most to the 64 KiB blocks that hold its bytes.
     * 읽기 외에 무엇을 하는지 알 수 없으므로 최대 범위를 해당 바이트가 들어 있는 64 KiB 블록으로 잡는다. */
    if (c.addr_len != 0u && writes != 0u &&
        kw_guard_write(dev, 0u, c.addr & ~0xFFFFu, ((c.addr & 0xFFFFu) + (c.len != 0u ? c.len : 1u) + 0xFFFFu) & ~0xFFFFu) != KW_OK)
        return KW_EPERM;
    /* Asked before the write enable, which would stay behind when the controller refuses the command.
     * 컨트롤러가 명령을 거부하면 쓰기 허용만 남게 되므로 쓰기를 허용하기 전에 확인한다. */
    r = nor_addr_io(dev, cmd | NOR_CHECK, c.addr, c.data, c.len);
    if (r != KW_OK || check != 0u)
        return r;
    /* Whatever it is, it may have set the chip to work: also without the flag, behind a write enable that an earlier command
     * has not used up. The next operation looks once.
     * 어떤 명령이든 칩이 작업을 시작했을 수 있다. 플래그가 없어도 앞선 명령이 쓰기 허용을 소모하지 않았다면 가능하다. 다음
     * 작업에서 한 번 확인한다. */
    nor_data(dev)->state |= NOR_ST_BUSY;
    if (wren != 0u)
        r = nor_wren(dev);
    if (r == KW_OK)
        r = nor_addr_io(dev, cmd, c.addr, c.data, c.len);
    return r == KW_OK && wren != 0u ? nor_wait(dev, nor_data(dev)->fam->t_64k * 100u) : r;
}

/* ---- the operations of the class ------------------------------------------------------------------
 * 클래스 연산 */
/* One frame around all of them.
 * 모든 연산에 공통 프레임 하나를 쓴다. */
static int nor_op(nor_dev_t dev, uint32_t kind, uint32_t a, void *p, uint32_t b)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t held = 0u, open = 0u, size = d->size;
    int r = kw_dev_is_ready(dev) ? nor_ask(dev, kind, a, p, b) : KW_ENODEV;

    if (r == KW_OK)
        r = nor_enter(dev, &held);
    if (r == KW_OK && (kind >= OP_SREG || d->size != size))
        r = nor_ask(dev, kind, a, p, b);                /* a resume meanwhile may have found another chip
                                                         * 그사이 재개하면서 다른 칩을 발견했을 수 있다. */
    if (held != 0u && kind >= OP_SEC_WRITE)
        open = kw_atomic_get(&d->sec_open);
    if (held != 0u)
        d->sec_now = (uint8_t)open;
    if (kw_atomic_get(&d->sec_open) != 0u)
        kw_atomic_set(&d->sec_open, 0u);                /* used up, whatever comes of this call
                                                         * 이번 호출의 결과와 관계없이 소모한다. */
    if (r == KW_OK) {
        switch (kind) {
        case OP_READ:       r = nor_read(dev, a, p, b); break;
        case OP_PROTECTION: r = nor_protection(dev, p); break;
        case OP_UID:        r = nor_uid(dev, p, b); break;
        case OP_SEC_READ:   r = nor_sec_do(dev, SEC_READ, a, p, b, 0u, &held); break;
        case OP_SREG:       r = nor_sreg(dev, a, b, p); break;
        case OP_CMD:        r = nor_user_cmd(dev, p); break;
#if !KW_CFG_SPI_NOR_READ_ONLY
        case OP_PROTECT:    r = nor_protect(dev, p, a); break;
        case OP_SEAL:       r = nor_seal(dev, a, b); break;
        case OP_WRITE:      r = nor_write(dev, a, p, b, &held); break;
        case OP_ERASE:      r = nor_erase(dev, a, b, &held); break;
        case OP_SEC_UNLOCK: r = nor_sec_unlock(dev, a, b); break;
        case OP_SEC_WRITE:  r = nor_sec_do(dev, SEC_WRITE, a, p, b, open, &held); break;
        case OP_SEC_ERASE:  r = nor_sec_do(dev, SEC_ERASE, a, NULL, b, open, &held); break;
#endif
        default:            r = KW_ENOTSUP; break;
        }
    }
    if (held != 0u) {
        d->sec_now = 0u;
        kw_spi_unlock(nor_cfg(dev)->bus);
    }
    return r;
}

static int spi_nor_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len) { return nor_op(dev, OP_READ, off, buf, len); }
static int spi_nor_protection(nor_dev_t dev, struct kw_flash_prot *p) { return nor_op(dev, OP_PROTECTION, 0u, p, 0u); }
static int spi_nor_uid(nor_dev_t dev, uint8_t *buf, uint32_t len) { return nor_op(dev, OP_UID, 0u, buf, len); }
static int spi_nor_sec_read(nor_dev_t dev, uint32_t off, void *buf, uint32_t len)
{
    return nor_op(dev, OP_SEC_READ, off, buf, len);
}
static int spi_nor_sreg(nor_dev_t dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    return nor_op(dev, OP_SREG, reg, now, mask_val);
}
static int spi_nor_cmd(nor_dev_t dev, const struct kw_flash_cmd *c) { return nor_op(dev, OP_CMD, 0u, (void *)(uintptr_t)c, 0u); }
#if !KW_CFG_SPI_NOR_READ_ONLY
static int spi_nor_protect(nor_dev_t dev, struct kw_flash_range *r, uint32_t how) { return nor_op(dev, OP_PROTECT, how, r, 0u); }
static int spi_nor_seal(nor_dev_t dev, uint32_t what, uint32_t key) { return nor_op(dev, OP_SEAL, what, NULL, key); }
static int spi_nor_write(nor_dev_t dev, uint32_t off, const void *buf, uint32_t len)
{
    return nor_op(dev, OP_WRITE, off, (void *)(uintptr_t)buf, len);
}
static int spi_nor_erase(nor_dev_t dev, uint32_t off, uint32_t len) { return nor_op(dev, OP_ERASE, off, NULL, len); }
static int spi_nor_sec_write(nor_dev_t dev, uint32_t off, const void *buf, uint32_t len)
{
    return nor_op(dev, OP_SEC_WRITE, off, (void *)(uintptr_t)buf, len);
}
static int spi_nor_sec_erase(nor_dev_t dev, uint32_t off, uint32_t len) { return nor_op(dev, OP_SEC_ERASE, off, NULL, len); }
static int spi_nor_sec_unlock(nor_dev_t dev, uint32_t reg, uint32_t key) { return nor_op(dev, OP_SEC_UNLOCK, reg, NULL, key); }
#endif

/* A resume makes the description of the chip anew under the lock of the bus: who only reads it takes the lock, too, but sends
 * nothing and does not wait for an erase.
 * 재개 시 버스를 잠그고 칩 정보를 다시 만든다. 읽기만 하는 쪽도 잠금을 잡지만 아무것도 보내지 않고 지우기도 기다리지 않는다. */
static int nor_snapshot_lock(nor_dev_t dev)
{
    const struct kw_device *bus = nor_cfg(dev)->bus;
    int r;

    if (!kw_dev_is_ready(dev))
        return KW_ENODEV;
    r = kw_spi_lock(bus);
    if (r == KW_OK && !kw_dev_is_ready(dev)) {
        kw_spi_unlock(bus);
        return KW_ENODEV;
    }
    return r;
}

static int spi_nor_geometry(nor_dev_t dev, struct kw_storage_geometry *g)
{
    int r = nor_snapshot_lock(dev);

    if (r != KW_OK)
        return r;
    g->unit = 1u;
    g->count = nor_data(dev)->size;
    g->erase_units = NOR_SECTOR;
    g->flags = KW_STORAGE_F_AND_WRITE;
    if (KW_CFG_SPI_NOR_READ_ONLY || nor_fixed(dev) != 0u)
        g->flags |= KW_STORAGE_F_READ_ONLY;
    kw_spi_unlock(nor_cfg(dev)->bus);
    return KW_OK;
}

static uint32_t nor_caps(const struct spi_nor_data *d)
{
    const struct spi_nor_family *f = d->fam;
    uint32_t doubt = (d->state & NOR_ST_SIZE) != 0u ? KW_FLASH_CAP_SIZE_DOUBT : 0u;
    uint32_t c = KW_FLASH_CAP_ERASE_32K | KW_FLASH_CAP_ERASE_64K | KW_FLASH_CAP_PROT | doubt;

    if (d->part == 0u)
        return KW_FLASH_CAP_UNKNOWN | doubt;
    if (d->erase_min == NOR_PAGE)
        c |= KW_FLASH_CAP_ERASE_PAGE;
    if ((f->sr & NOR_QE_MASK) != 0u)
        c |= KW_FLASH_CAP_QUAD;
    if ((f->prot & NOR_P_VOL) != 0u)
        c |= KW_FLASH_CAP_PROT_VOLATILE;
    if ((f->prot & NOR_P_B) != 0u)
        c |= KW_FLASH_CAP_BOTTOM_ONEWAY;
    if ((f->prot & (NOR_P_FAIL2 | NOR_P_FAILB)) != 0u)
        c |= KW_FLASH_CAP_FAIL_BITS;
    if (f->units != 0u)
        c |= f->units == NOR_U_DPB ? KW_FLASH_CAP_UNITS | KW_FLASH_CAP_UNITS_ONEWAY : KW_FLASH_CAP_UNITS;
    if (f->sec != 0u)
        c |= (f->sec & NOR_SEC_REGS) != 0u ? KW_FLASH_CAP_SEC | KW_FLASH_CAP_SEC_ERASE : KW_FLASH_CAP_SEC;
    if (f->seal != 0u)
        c |= KW_FLASH_CAP_SEAL_POWER;
    if ((f->seal & NOR_L_PERM) != 0u && d->ambiguous == 0u)
        c |= KW_FLASH_CAP_SEAL_PERM;
    return d->ambiguous != 0u ? c | KW_FLASH_CAP_AMBIGUOUS : c;
}

static int spi_nor_info(nor_dev_t dev, struct kw_flash_info *fi)
{
    const struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f;
    int r = nor_snapshot_lock(dev);

    if (r != KW_OK)
        return r;
    f = d->fam;
    memset(fi, 0, sizeof *fi);
    fi->size = d->size;
    fi->caps = nor_caps(d);
    memcpy(fi->id, d->id, sizeof fi->id);
    fi->part = d->part;
    fi->lines_rd = nor_read_lines[d->rd];
    fi->lines_wr = d->wr != 0u ? 4u : 1u;
    fi->sec_count = (f->sec >> 2) & 3u;
    fi->uid_len = (uint8_t)((f->misc & 3u) * 8u);
    fi->sec_size = f->sec != 0u ? (uint16_t)(1u << (f->sec >> 4)) : 0u;
    fi->erase_min = d->erase_min;
    fi->ms_erase_4k = (uint16_t)nor_ms_4k(dev);
    fi->ms_erase_64k = f->t_64k != 0u ? (uint16_t)(f->t_64k * 100u) : fi->ms_erase_4k;
    kw_spi_unlock(nor_cfg(dev)->bus);
    return KW_OK;
}

/* ---- start ----------------------------------------------------------------------------------------
 * 시작 */
#define START_HZ    33000000u               /* what every chip takes: until its entry is known
                                             * 칩 항목을 확인할 때까지는 모든 칩이 지원하는 값을 쓴다. */
#define MHZ         1000000u

static int nor_can(nor_dev_t dev, uint32_t cmd)
{
    return nor_addr_io(dev, cmd | NOR_CHECK, 0u, NULL, 1u) == KW_OK;
}

/* Chooses the read and the program command and the clock: what the board has wired, the chip has enabled and the
 * controller can make, if it is faster than one line. One configuration serves all commands.
 * 보드에 연결되어 있고 칩에서 켜져 있으며 컨트롤러가 지원하는 방식 중 한 선보다 빠른 방식으로 읽기 명령, 프로그램 명령, 클록을
 * 고른다. 모든 명령에 같은 설정을 쓴다. */
static void nor_choose(nor_dev_t dev)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    uint32_t hz1 = cfg->max_hz, hz4 = f->mhz4 * MHZ, quad, i, lines;

    d->wr = 0u;
    d->rd = RD_PLAIN;
    if (d->part != 0u || (cfg->flags & SPI_NOR_F_FAST_READ) != 0u)
        d->rd = RD_FAST;
    if (d->part != 0u && hz1 > f->mhz * MHZ)
        hz1 = f->mhz * MHZ;
    d->spi.hz = hz1;
    if (d->part == 0u)
        return;
    if (hz4 > hz1)
        hz4 = hz1;
    quad = nor_is_mx(f) ? d->st[0] & NOR_SR1_QE_MX : d->st[1] & NOR_SR2_QE;
    for (i = RD_QUAD_ADDR; i > RD_FAST; i--) {
        lines = nor_read_lines[i];
        if (cfg->rx_width < lines || (lines == 4u && quad == 0u) || hz4 * lines <= hz1)
            continue;
        if (i == RD_QUAD_ADDR && (cfg->tx_width != 4u || ((f->sr & NOR_DC_SR2) != 0u && (d->st[1] & 0x10u) != 0u) ||
                                  ((f->sr & NOR_DC_SR3) != 0u && (d->st[2] & 0x01u) != 0u)))
            continue;
        d->spi.hz = hz4;
        if (nor_can(dev, nor_reads[i])) {
            d->rd = (uint8_t)i;
            break;
        }
        d->spi.hz = hz1;
    }
#if !KW_CFG_SPI_NOR_READ_ONLY
    i = (f->misc & NOR_M_PP38) != 0u ? 2u : 1u;
    if (d->rd >= RD_QUAD && cfg->tx_width == 4u && nor_can(dev, nor_writes[i] | NOR_OUT))
        d->wr = (uint8_t)i;
#endif
}

#if KW_CFG_SPI_NOR_SFDP
static uint32_t nor_le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* The table of parameters of the chip (JEDEC JESD216): the size, and for a chip without an entry the 4 KiB erase command.
 * *size stays 0 if there is no such table.
 * 칩의 매개변수 표(JEDEC JESD216)에서 크기를 읽고 등록되지 않은 칩이면 4 KiB 지우기 명령도 읽는다. 표가 없으면 *size는 0으로
 * 남는다. */
static int nor_sfdp(nor_dev_t dev, uint32_t *size)
{
    const uint32_t cmd = NOR_CMD(0x5Au, 3u, 8u, 0u);
    struct spi_nor_data *d = nor_data(dev);
    uint8_t h[16];
    uint32_t v;
    int r = nor_addr_io(dev, cmd, 0u, h, sizeof h);

    /* Header, and the pointer to the first table, which has at least 9 words.
     * 헤더와 첫 표를 가리키는 포인터. 첫 표는 최소 9워드다. */
    if (r != KW_OK || nor_le32(h) != 0x50444653u || h[8] != 0u || h[11] < 9u)
        return r;
    v = nor_le32(&h[12]) & 0xFFFFFFu;
    if (!kw_span_ok(v, 8u, SPI_NOR_MAX_SIZE))
        return KW_OK;
    r = nor_addr_io(dev, cmd, v, h, 8u);
    if (r != KW_OK)
        return r;
    v = nor_le32(&h[4]);
    *size = (v & 0x80000000u) != 0u ? 0xFFFFFFFFu : v / 8u + 1u;            /* highest bit number, or a power of two
         * 최상위 비트 번호 또는 2의 거듭제곱 */
    if (d->part == 0u)                                  /* no other opcode is taken for one that erases 4 KiB
                                                         * 다른 opcode는 4 KiB 지우기 명령으로 인정하지 않는다. */
        d->op_4k = (h[0] & 3u) == 1u && (h[1] == NOR_OP_SE4K || h[1] == 0xD7u) ? h[1] : 0u;
    return KW_OK;
}
#endif

/* 1: a chip with 3 address bytes can have this size.
 * 1이면 주소가 3바이트인 칩이 가질 수 있는 크기다. */
static uint32_t nor_plausible(uint32_t size) { return size >= 0x10000u && size <= SPI_NOR_MAX_SIZE && (size & (size - 1u)) == 0u; }

/* The size of the chip, from two sources: the capacity code of its ID (Macronix counts from 30h on its 1.8 V parts) and its own
 * table. One that is silent is no contradiction. If they differ the smaller size is taken, and nothing is written. The node is
 * asked last: it must not say more than the chip has, and counts alone only if neither source says anything.
 * 칩 크기를 ID의 용량 코드(Macronix 1.8 V 부품은 30h부터 센다)와 칩 자체 표에서 구한다. 한쪽에 값이 없어도 불일치로 보지
 * 않는다. 값이 다르면 작은 쪽을 쓰고 아무것도 기록하지 않는다. 노드는 마지막으로 확인한다. 노드의 값은 실제 용량을 넘을 수
 * 없으며 두 출처 모두 값이 없을 때만 단독으로 쓴다. */
static int nor_find_size(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    uint32_t code = d->id[2], want = nor_cfg(dev)->size, size, most, told = 0u;
    int r = KW_OK;

    if (d->id[0] == 0xC2u && code >= 0x30u)
        code -= 0x20u;
    size = code > 0x18u && code <= 0x22u ? 0xFFFFFFFFu : nor_size(code);
#if KW_CFG_SPI_NOR_SFDP
    r = nor_sfdp(dev, &told);
#endif
    if (r != KW_OK)
        return r;
    if (size == 0u)
        size = told;
    most = size;
    if (!KW_GUARD_CHECK(NOR_L1, told == 0u || told == size)) {
        d->state |= NOR_ST_SIZE;
        if (nor_plausible(told) != 0u && told < size)
            size = told;
        else if (nor_plausible(told) != 0u)
            most = told;
    }
    if (size > SPI_NOR_MAX_SIZE)
        return KW_ENOTSUP;
    if (size == 0u)
        size = most = want;
    if (nor_plausible(size) == 0u || most < want)
        return KW_EINVAL;
    d->size = size;
    kw_seal_set(&d->top, size);
    return KW_OK;
}

/* A known chip that is idle: ends whatever volatile state an earlier program has left (protection, dummy clocks, page size,
 * burst wrap, OTP mode).
 * 알려진 칩이 유휴 상태일 때 앞선 프로그램이 남긴 휘발성 설정(보호, 더미 클록, 페이지 크기, 버스트 랩, OTP 모드)을 해제한다. */
static int nor_renew(nor_dev_t dev)
{
    const struct spi_nor_family *f = nor_data(dev)->fam;
    int r = nor_cmd(dev, NOR_OP_RSTEN);

    if (r == KW_OK)
        r = nor_cmd(dev, NOR_OP_RST);
    if (r != KW_OK)
        return r;
    nor_delay(dev, NOR_RESET_US);
    r = nor_wait(dev, f->t_w);
    return r == KW_OK && (f->sec & NOR_SEC_OTP) != 0u ? nor_cmd(dev, NOR_OP_EXSO) : r;
}

/* Behind nor_renew() the registers show their stored values. Everything that is ever written into them is made from this copy.
 * nor_renew() 뒤에는 레지스터에 비휘발성 저장값이 보인다. 이후 레지스터에 쓸 값은 모두 이 복사본으로 만든다. */
static int nor_known(nor_dev_t dev)
{
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_family *f = d->fam;
    int r = nor_sr_read(dev, d->st);

    if (r != KW_OK)
        return r;
    if ((f->misc & NOR_M_PAGE) != 0u && !((f->misc & NOR_M_DP) != 0u && (d->st[2] & 0x80u) != 0u))
        d->erase_min = NOR_PAGE;
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (nor_cfg(dev)->rx_width == 4u && (f->sr & NOR_QE_MASK) != NOR_QE_NONE) {
        /* Once in the life of the chip: the bit is stored. If it does not set, fewer lines are used.
         * 비트가 비휘발성으로 저장되므로 칩 수명 동안 한 번만 설정한다. 설정되지 않으면 선 수를 줄인다. */
        uint32_t i = nor_is_mx(f) ? 0u : 1u;
        uint8_t m[3] = { 0u, 0u, 0u };

        m[i] = i == 0u ? NOR_SR1_QE_MX : NOR_SR2_QE;
        (void)nor_sr_set(dev, m, m, 1u, (uint32_t)m[0] | (uint32_t)m[1] << 8);
        r = nor_ready(dev);
    }
#endif
    return r;
}

static int nor_start(nor_dev_t dev)
{
    const struct spi_nor_cfg *cfg = nor_cfg(dev);
    struct spi_nor_data *d = nor_data(dev);
    const struct spi_nor_part *p;
    static const struct spi_nor_family unknown;
    uint8_t ones = 0xFFu;
    int r;

    d->spi = (struct kw_spi_config){ .hz = cfg->max_hz < START_HZ ? cfg->max_hz : START_HZ, .mode = KW_SPI_MODE_0,
                                     .bits = 8u, .cs = cfg->cs };
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (d->begun != d->ended)                           /* nobody saw the end of an erase: the suspend gave up
                                                         * 지우기 완료를 아무도 확인하지 못했다. suspend가 기다리다 포기했다. */
        nor_erase_ended(dev, KW_EIO);
#endif
    d->state = NOR_ST_READY;
    d->unsure = d->asked[0] = d->asked[1] = 0u;
    d->fam = &unknown;
    d->part = 0u;
    d->ambiguous = 0u;
    d->erase_min = NOR_SECTOR;
    d->op_4k = NOR_OP_SE4K;
    kw_atomic_set(&d->sec_open, 0u);
    d->sec_now = 0u;
    kw_seal_set(&d->top, SPI_NOR_MAX_SIZE);             /* until the size is known: what 3 address bytes reach
                                                         * 크기를 알기 전에는 주소 3바이트로 접근 가능한 범위를 쓴다. */
    /* Two bytes of ones end a continuous read that other software may have left; they are no command otherwise.
     * 모든 비트가 1인 두 바이트를 보내 다른 소프트웨어가 남겼을 수 있는 연속 읽기를 끝낸다. 그 외에는 명령으로 처리되지
     * 않는다. */
    r = nor_io(dev, NOR_CMD(0xFFu, 0u, 0u, KW_SPI_MEM_OUT), &ones, 1u);
    if (r == KW_OK)
        r = nor_detect(dev, d->id, 10u * cfg->erase_ms);
    if (r != KW_OK)
        return r;
    p = spi_nor_find_part(d->id, cfg->part);
    if (cfg->part != 0u && (p == NULL || memcmp(p->id, d->id, sizeof d->id) != 0))
        return KW_ENODEV;
    if (p != NULL) {
        d->fam = spi_nor_family_of(p);
        d->part = p->part;
        d->ambiguous = cfg->part == 0u && (p->flags & NOR_PF_SHARED_ID) != 0u;
    }
    if (p != NULL)
        r = nor_renew(dev);
    if (r == KW_OK)
        r = nor_find_size(dev);
    if (r == KW_OK && p != NULL)
        r = nor_known(dev);
    if (r != KW_OK)
        return r;
    nor_choose(dev);
#if !KW_CFG_SPI_NOR_READ_ONLY
    if (cfg->n_protect != 0u && (d->state & NOR_ST_SIZE) == 0u) {       /* else nothing is written, and no range is known
         * 그렇지 않으면 아무것도 쓰지 않고 범위도 알 수 없다. */
        struct kw_flash_range q;

        if (cfg->n_protect != 2u)
            return KW_EINVAL;
        q.off = cfg->protect[0];
        q.len = cfg->protect[1];
        r = nor_protect(dev, &q, KW_FLASH_PROT_VOLATILE);
        if (r == KW_ENOTSUP)                            /* this chip knows only the stored form
                                                         * 이 칩은 비휘발성 저장 방식만 지원한다. */
            r = nor_protect(dev, &q, KW_FLASH_PROT_STORED);
    }
#endif
    return r;
}

/* Start of a chip, for probe and resume: finds out what it is, resets it, enables four lines if the board has them, chooses
 * the commands and applies kw,protect-at-start. A chip whose ID and table (SFDP) tell different sizes starts with the smaller
 * one and is not written: NOR_ST_SIZE. Can be repeated.
 *   KW_OK
 *   KW_ENODEV    no chip answers (the driver core takes that for "not fitted"), or the node names a part with another ID
 *   KW_ETIMEOUT  a chip answers but stays busy for 10 x kw,erase-timeout-ms
 *   KW_ENOTSUP   the chip is larger than 16 MiB, or kw,protect-at-start on a chip without protection
 *   KW_EINVAL    nothing tells the size, or something that no such chip has, the chip is smaller than the node says, or a
 *                malformed kw,protect-at-start
 *   KW_EIO       two reads of the status registers differ, or the protection did not set
 *   KW_ERANGE, KW_EPERM, KW_EPROT   kw,protect-at-start cannot be set: kw_flash_protect()
 *   other        an error of the bus controller, unchanged
 *   KW_EGUARD    not the driver core calls: a chip in use, which may be erasing, would be reset. Nothing was sent
 * Thread or boot.
 * probe와 resume에서 칩을 시작한다. 칩을 식별하고 리셋한 뒤 보드에 선이 네 개 있으면 모두 켠다. 명령을 고르고
 * kw,protect-at-start를 적용한다. ID와 표(SFDP)가 가리키는 크기가 다르면 작은 쪽으로 시작하고 쓰지 않는다(NOR_ST_SIZE). 반복
 * 호출할 수 있다. 성공하면 KW_OK다. 응답이 없거나(드라이버 코어는 미장착으로 본다) 노드가 다른 ID의 부품을 지정하면
 * KW_ENODEV다. 칩이 응답하지만 kw,erase-timeout-ms의 10배 동안 계속 사용 중이면 KW_ETIMEOUT이다. 칩이 16 MiB보다 크거나 보호
 * 기능이 없는 칩에 kw,protect-at-start를 지정하면 KW_ENOTSUP이다. 크기를 알 수 없거나 가능한 크기가 아니거나 칩이 노드 값보다
 * 작거나 kw,protect-at-start 형식이 잘못되면 KW_EINVAL이다. 상태 레지스터를 두 번 읽은 값이 다르거나 보호가 설정되지 않으면
 * KW_EIO다. kw,protect-at-start를 설정할 수 없으면 kw_flash_protect()의 KW_ERANGE, KW_EPERM, KW_EPROT가 나온다. 그 밖의 버스
 * 컨트롤러 오류는 그대로 반환한다. 드라이버 코어 외부에서 호출하면 사용 중이거나 지우는 중인 칩이 리셋될 수 있으므로 아무것도
 * 보내지 않고 KW_EGUARD를 반환한다. 스레드 또는 부팅 중에 호출한다. */
static int spi_nor_hw_init(const struct kw_device *dev)
{
    int r = kw_spi_flash_life(dev, KW_SPI_LIFE_START);
    const struct kw_device *bus = nor_cfg(dev)->bus;

    if (r == KW_OK)
        r = kw_spi_lock(bus);
    if (r != KW_OK)
        return r;
    r = nor_start(dev);
    kw_spi_unlock(bus);
    return r;
}

/* Waits for the piece that runs: by taking the bus, and for an erase until the chip is ready. The next piece finds a device that
 * is not ready. A chip that does not come to an end, or that cannot be asked, does not keep the system from sleeping.
 * 버스를 확보해 진행 중인 작업 단위가 끝나기를 기다린다. 지우기는 칩이 준비될 때까지 기다린다. 다음 작업 단위에서는 장치가
 * 준비되지 않은 상태로 보인다. 작업이 끝나지 않거나 상태를 읽을 수 없는 칩 때문에 시스템의 절전 진입을 막지는 않는다. */
static int spi_nor_suspend(const struct kw_device *dev)
{
    int r = kw_spi_flash_life(dev, KW_SPI_LIFE_STOP);
    const struct kw_device *bus = nor_cfg(dev)->bus;
#if !KW_CFG_SPI_NOR_READ_ONLY
    uint32_t waited = 0u, busy;
#endif

    if (r != KW_OK)
        return r;
    for (;;) {
        r = kw_spi_bus_lock(bus);
        if (r != KW_OK)
            return r;
#if !KW_CFG_SPI_NOR_READ_ONLY
        if ((nor_data(dev)->state & NOR_ST_ERASE) != 0u && nor_erase_look(dev, &busy) == KW_OK && busy != 0u &&
            waited < nor_patience(dev) * 1000u) {
            kw_spi_bus_unlock(bus);
            waited += nor_pause(dev, NOR_TICK_US);
            continue;
        }
#endif
        kw_spi_bus_unlock(bus);
        return KW_OK;
    }
}

static void spi_nor_remove(const struct kw_device *dev) { (void)spi_nor_suspend(dev); }

const struct kw_flash_ops spi_nor_api = {
    .read = spi_nor_read, .geometry = spi_nor_geometry, .info = spi_nor_info,
    .protection = spi_nor_protection, .sreg = spi_nor_sreg, .sec_read = spi_nor_sec_read, .uid = spi_nor_uid, .cmd = spi_nor_cmd,
#if !KW_CFG_SPI_NOR_READ_ONLY
    .write = spi_nor_write, .erase = spi_nor_erase, .protect = spi_nor_protect, .seal = spi_nor_seal,
    .sec_write = spi_nor_sec_write, .sec_erase = spi_nor_sec_erase, .sec_unlock = spi_nor_sec_unlock,
#endif
};

const struct kw_driver kw_drv_spi_nor = {
    .probe = spi_nor_hw_init, .remove = spi_nor_remove, .suspend = spi_nor_suspend, .resume = spi_nor_hw_init, .api = &spi_nor_api,
};
