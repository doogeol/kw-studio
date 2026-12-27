/* SPI NOR flash behind the callbacks of the application (kw/spinor.h). It uses the kernel only, not the driver model.
 *
 * A chip ignores the address bits that it does not need: behind its end lies its start, and an erase there destroys what
 * nobody named. So every request passes two checks that share nothing (kw/guard.h): nor_span() looks at what the caller said,
 * in blocks; nor_issue() looks at the address on the wire, against the sealed size and the rules of the command.
 * 애플리케이션 콜백으로 접근하는 SPI NOR 플래시(kw/spinor.h)다. 드라이버 모델 없이 커널만 쓴다. 칩은 필요 없는 주소 비트를
 * 무시하므로 끝을 넘으면 처음으로 돌아가고 그곳을 지우면 지정하지 않은 내용이 사라진다. 그래서 모든 요청에 독립적인 검사 두
 * 가지를 적용한다(kw/guard.h). nor_span()은 호출자가 지정한 블록 범위를 검사하고 nor_issue()는 전송할 주소를 봉인된 크기와
 * 명령 규칙에 대조한다. */
#include <kw/guard.h>
#include <kw/kw.h>
#include <kw/spinor.h>

typedef kw_spinor_t *nor_dev_t;
#define NOR_MAX_POLLS   4000000u    /* the only bound of a wait whose pauses the application makes
                                     * 애플리케이션이 대기 간격을 정할 때 적용하는 유일한 대기 한도 */
#define NOR_TICK_US     (1000000u / KW_CFG_TICK_HZ)

/* ---- one chip-select cycle ------------------------------------------------------------------------
 * 칩 선택 한 주기 */
static void nor_io(nor_dev_t n, const uint8_t *hdr, uint32_t hdr_len, const void *tx, void *rx, uint32_t len)
{
    n->select(n->ctx, 1);
    n->xfer(n->ctx, hdr, NULL, hdr_len);
    if (len != 0u)
        n->xfer(n->ctx, tx, rx, len);
    n->select(n->ctx, 0);
}

static int nor_get(nor_dev_t n, uint32_t op, uint8_t *v, uint32_t len)
{
    uint8_t opcode = (uint8_t)op;

    nor_io(n, &opcode, 1u, NULL, v, len);
    return KW_OK;
}

static int nor_cmd(nor_dev_t n, uint32_t op) { return nor_get(n, op, NULL, 0u); }

/* Sleeps where the caller may block, else spins. kw_drv_sleep() is not here: it belongs to the driver model.
 * 호출자가 블록될 수 있으면 잠들고 아니면 반복해서 기다린다. kw_drv_sleep()은 드라이버 모델에 속하므로 여기서는 쓰지 않는다. */
static uint32_t nor_pause(nor_dev_t n, uint32_t us)
{
    kw_tick_t t0;
    uint32_t ticks;

    if (n->wait != NULL) {
        n->wait(n->ctx);
        return 0u;
    }
    if (((kw_cores_online() >> kw_core_id()) & 1u) != 0u) {
        t0 = kw_tick_get();
        if (kw_thread_sleep((us + NOR_TICK_US - 1u) / NOR_TICK_US + 1u) == KW_OK) {
            ticks = (uint32_t)(kw_tick_get() - t0);         /* fewer than asked for if somebody woke the thread
                                                             * 누군가 스레드를 깨웠으면 요청한 시간보다 짧다. */
            return ticks > 1u ? (ticks - 1u) * NOR_TICK_US : 0u;
        }
    }
    kw_busy_wait(us);
    return us;
}

#if KW_CFG_SPI_NOR_SOFT_RESET
static void nor_delay(nor_dev_t n, uint32_t us)
{
    (void)n;
    kw_busy_wait(us);
}
#endif

static uint8_t *nor_state(nor_dev_t n) { return &n->state; }

#include "spi_nor_cmd.h"

/* Called from two places each, and small only if they stay functions.
 * 각각 두 곳에서 호출하므로 함수로 유지해야 코드가 작다. */
#define NOR_SHARED __attribute__((noinline))

/* ---- the two checks of a request -------------------------------------------------------------------
 * 요청에 대한 두 가지 검사 */
#define NOR_ADDR_END    0x1000000u      /* 3 address bytes reach no further, whatever size is stored
                                         * 저장된 크기와 관계없이 주소 3바이트로는 여기까지만 접근한다. */

/* Issue check. What a command touches follows from its opcode: an erase clears a whole sector, though it carries no data.
 * 명령을 보낼 때 검사한다. 명령의 영향 범위는 opcode로 정한다. 지우기는 데이터를 보내지 않아도 섹터 전체를 지운다. */
static int nor_issue(const kw_spinor_t *n, uint32_t op, uint32_t addr, uint32_t len)
{
    uint32_t touched = len, end = n->top.v < NOR_ADDR_END ? n->top.v : NOR_ADDR_END, site = KW_GUARD_SITE_SEAL;
    int form = len != 0u;

    if (op == NOR_OP_SE4K) {
        form = len == 0u && (addr & (NOR_SECTOR - 1u)) == 0u;
        touched = NOR_SECTOR;
    } else if (op == NOR_OP_PP) {
        form = form && len <= NOR_PAGE - (addr & (NOR_PAGE - 1u));
    } else {
        form = form && op == NOR_OP_READ;
    }
    if (KW_GUARD_CHECK(SEAL, kw_seal_ok(&n->top))) {
        if (KW_GUARD_CHECK(SPINOR_L4, form && kw_span_ok(addr, touched, end)))
            return KW_OK;
        site = KW_GUARD_SITE_SPINOR;
    }
    return kw_guard_trip(site, addr, touched);
}

/* Entry check, then the way from blocks to bytes. KW_OK and *addr; KW_EINVAL: no such block, or the piece leaves its block.
 * KW_EGUARD: the product or the sum wraps, or the piece leaves the chip. That cannot be behind the entry check; it is asked
 * here because a wrapped address looks like a good one to nor_issue(), and because a program of many pages must stop before
 * its first one.
 * 진입 시 검사한 뒤 블록을 바이트로 변환한다. 성공하면 *addr을 채우고 KW_OK를 반환한다. 해당 블록이 없거나 요청 구간이 블록을
 * 벗어나면 KW_EINVAL이다. 곱이나 합이 넘쳐 돌아가거나 요청 구간이 칩을 벗어나면 KW_EGUARD다. 진입 검사 뒤에는 일어날 수 없지만
 * 넘쳐 돌아간 주소도 nor_issue()에는 정상으로 보이고 여러 페이지를 프로그램할 때는 첫 페이지 전에 멈춰야 하므로 여기서
 * 확인한다. */
static NOR_SHARED int nor_span(const kw_spinor_t *n, uint32_t block, uint32_t off, uint32_t size, uint32_t *addr)
{
    if (!KW_GUARD_CHECK(SPINOR_L2, block < n->dev.block_count && kw_span_ok(off, size, NOR_SECTOR)))
        return KW_EINVAL;
    if (!KW_GUARD_CHECK(SPINOR_L4, kw_span_mul(block, NOR_SECTOR, addr) && kw_span_add(*addr, off, addr) &&
                                   (kw_span_ok(*addr, size, n->top.v) || !kw_seal_ok(&n->top))))    /* nor_issue() tells
                                        * nor_issue()가 판정한다. */
        return kw_guard_trip(KW_GUARD_SITE_SPINOR, block, size);
    return KW_OK;
}

/* THE ONLY SENDER of an address. It also enables the write in front of a program or an erase, behind the check: a chip whose
 * request was refused is not left with an open write enable. KW_EGUARD: nothing was sent.
 * 주소를 보내는 유일한 곳이다. 검사 뒤 프로그램이나 지우기 전에 쓰기도 허용하므로 요청이 거부된 칩에 쓰기 허용이 남지 않는다.
 * KW_EGUARD면 아무것도 보내지 않았다. */
static NOR_SHARED int nor_addr_io(nor_dev_t n, uint32_t op, uint32_t addr, const void *tx, void *rx, uint32_t len)
{
    const uint8_t hdr[4] = { (uint8_t)op, (uint8_t)(addr >> 16), (uint8_t)(addr >> 8), (uint8_t)addr };
    int r = nor_issue(n, op, addr, len);

    if (r == KW_OK && op != NOR_OP_READ)
        r = nor_wren(n);
    if (r == KW_OK)
        nor_io(n, hdr, sizeof hdr, tx, rx, len);
    return r;
}

/* ---- the block device -----------------------------------------------------------------------------
 * 블록 장치 */
#define PROGRAM_MS  100u
#define ERASE_MS    3000u

static int nor_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    uint32_t addr;
    int r = KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, size)) ? nor_span(n, block, off, size, &addr) : KW_EINVAL;

    if (r != KW_OK || size == 0u)
        return r;
    r = nor_settle(n);
    return r == KW_OK ? nor_addr_io(n, NOR_OP_READ, addr, NULL, buf, size) : r;
}

/* In front of a program and an erase: 0, or 1: a guard has tripped since the start, nothing is written any more.
 * 프로그램과 지우기 직전에 검사한다. 정상이면 0, 시작 후 보호 기능이 작동한 적이 있으면 1이며 더는 쓰지 않는다. */
static int nor_locked(void) { return !KW_GUARD_CHECK(LATCH, !kw_guard_latched()); }

static int nor_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    nor_dev_t n = ctx;
    const uint8_t *p = buf;
    uint32_t addr, len;
    int r = nor_locked() ? KW_EGUARD : kw_span_mem(buf, size) ? nor_span(n, block, off, size, &addr) : KW_EINVAL;

    if (r != KW_OK || size == 0u)
        return r;
    r = nor_settle(n);
    while (size != 0u && r == KW_OK) {
        len = NOR_PAGE - (addr & (NOR_PAGE - 1u));          /* the address wraps at the end of a page
                                                             * 페이지 끝에서 주소가 처음으로 돌아간다. */
        if (len > size)
            len = size;
        r = nor_addr_io(n, NOR_OP_PP, addr, p, NULL, len);
        if (r != KW_OK)
            break;
        r = nor_wait(n, PROGRAM_MS);
        addr += len;
        p += len;
        size -= len;
    }
    return r;
}

static int nor_erase(void *ctx, uint32_t block)
{
    nor_dev_t n = ctx;
    uint32_t addr;
    int r = nor_locked() ? KW_EGUARD : nor_span(n, block, 0u, NOR_SECTOR, &addr);

    if (r == KW_OK)
        r = nor_settle(n);
    if (r == KW_OK)
        r = nor_addr_io(n, NOR_OP_SE4K, addr, NULL, NULL, 0u);
    return r == KW_OK ? nor_wait(n, ERASE_MS) : r;
}

int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes)
{
    uint32_t chip;

    if (nor == NULL || nor->select == NULL || nor->xfer == NULL)
        return KW_EINVAL;
    nor->state = NOR_ST_READY;
    if (nor_detect(nor, nor->id, 10u * ERASE_MS) != KW_OK)
        return KW_EIO;
    chip = nor_size(nor->id[2]);                            /* 0: unknown, or beyond 3 address bytes
                                                             * 0이면 알 수 없거나 주소 3바이트의 범위를 넘는다. */
    if (size_bytes == 0u)
        size_bytes = chip;
    if (!KW_GUARD_CHECK(SPINOR_L1, chip == 0u || size_bytes <= chip))       /* the board says more than there is
         * 보드가 지정한 용량이 실제보다 크다. */
        return KW_EINVAL;
    if (size_bytes > 0x1000000u || size_bytes < 4u * NOR_SECTOR || size_bytes % NOR_SECTOR != 0u)
        return KW_EINVAL;
    nor->size = size_bytes;
    kw_seal_set(&nor->top, chip != 0u && chip < size_bytes ? chip : size_bytes);
    nor->dev = (kw_blockdev_t){
        .read = nor_read, .prog = nor_prog, .erase = nor_erase, .sync = NULL, .ctx = nor,
        .read_size = 1u, .prog_size = 1u, .block_size = NOR_SECTOR, .block_count = size_bytes / NOR_SECTOR,
    };
    return KW_OK;
}
