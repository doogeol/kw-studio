/* Class core "spi": the lock of a bus, the checks in front of the controller, memory commands on a controller that knows only
 * plain transfers, and who may use the chip select of a flash.
 * "spi" 클래스 코어. 버스 락, 컨트롤러 앞단 검사, 일반 전송만 지원하는 컨트롤러의 메모리 명령, 플래시 칩 선택선의 사용 권한을
 * 관리한다. */
#include <string.h>
#include "devicetree_generated.h"
#include <kw/drivers/spi.h>
#include <kw/guard.h>
#include <kw/kw_atomic.h>
#include <kw/kw_export.h>
#include "spi/spi_owner.h"

_Static_assert(sizeof(struct kw_spi_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

KW_EXPORT_HEADER(spi, "kw/drivers/spi.h");
KW_EXPORT_RULE(spi, "const " KW_EXPORT_CODES
               " KW_SPI_CPHA KW_SPI_CPOL KW_SPI_MODE_0 KW_SPI_MODE_3 KW_SPI_CS_HIGH KW_SPI_LSB_FIRST KW_SPI_MEM_ADDR_2 "
               "KW_SPI_MEM_ADDR_4 KW_SPI_MEM_DATA_2 KW_SPI_MEM_DATA_4 KW_SPI_MEM_LINES KW_SPI_MEM_OUT KW_SPI_MEM_CHECK");

/* ---- the lock -------------------------------------------------------------------------------------
 * 락 */
#if KW_DT_SPI_FLASH_CS > 0
/* The state has one writer, the driver core, and only a device of the image has a mask here: that of a copy may say anything. The
 * core also calls remove() behind a probe() whose interrupt line was refused, in the state of a start.
 * 상태를 쓰는 곳은 드라이버 코어뿐이다. 복제한 장치의 상태는 임의의 값이 될 수 있어 이미지의 장치에만 여기서 마스크를 준다.
 * 코어는 probe() 후 인터럽트 선이 거부돼도 시작 상태에서 remove()를 호출한다. */
int kw_spi_life(const struct kw_device *bus, uint32_t what)
{
    if (KW_GUARD_CHECK(SPI_LIFE, kw_dt_spi_flash_cs(bus) != 0u && (kw_dev_state(bus) == KW_DEV_STARTING ||
                                                                   (what == KW_SPI_LIFE_STOP && kw_dev_state(bus) == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, what);
}
#endif

void kw_spi_bus_init(const struct kw_device *dev)
{
    struct kw_spi_bus *b = dev->data;

#if KW_DT_SPI_FLASH_CS > 0
    if (kw_dt_spi_flash_cs(dev) != 0u && kw_spi_life(dev, KW_SPI_LIFE_START) != KW_OK)
        return;
#endif
    (void)kw_drv_class_part(dev, sizeof *b, &b->lock);      /* the lock is the only kernel object in it
                                                             * 이 안의 커널 객체는 락 하나다. */
    kw_spi_cfg_forget(b);
}

int kw_spi_bus_lock(const struct kw_device *dev) { return kw_drv_mutex_lock(&((struct kw_spi_bus *)dev->data)->lock); }
void kw_spi_bus_unlock(const struct kw_device *dev) { kw_drv_mutex_unlock(&((struct kw_spi_bus *)dev->data)->lock); }

/* The state is asked twice. Before the lock: the data of a controller whose probe never ran are zero, and no thread may
 * wait for a mutex that was never initialised. Under the lock: the driver core changes the state before it calls suspend
 * and remove, which take the lock, too, so what is seen here holds until the unlock.
 * 상태를 두 번 확인한다. probe가 실행된 적 없는 컨트롤러의 데이터는 0이며 초기화하지 않은 mutex를 기다리면 안 되므로 락을 잡기
 * 전에 확인한다. 락을 잡은 뒤에도 확인한다. 드라이버 코어는 같은 락을 잡는 suspend와 remove를 호출하기 전에 상태를 바꾸므로
 * 여기서 확인한 상태는 락을 놓을 때까지 유효하다. */
static int spi_lock_ready(const struct kw_device *bus)
{
    struct kw_spi_bus *b = bus->data;
    int r;

    if (!kw_dev_is_ready(bus))
        return KW_ENODEV;
    r = kw_drv_mutex_lock(&b->lock);
    if (r != KW_OK)
        return r;
    if (!kw_dev_is_ready(bus)) {
        kw_drv_mutex_unlock(&b->lock);
        return KW_ENODEV;
    }
    return KW_OK;
}

int kw_spi_lock(const struct kw_device *bus)
{
    KW_DEVICE_REQUIRE(SPI, bus);
    return spi_lock_ready(bus);
}
KW_EXPORT(spi, kw_spi_lock);

void kw_spi_unlock(const struct kw_device *bus)
{
    if (!KW_DEVICE_IS(SPI, bus))
        return;
    kw_spi_bus_unlock(bus);
}
KW_EXPORT(spi, kw_spi_unlock);

/* 1 if the caller, thread `me`, holds the bus. Only the answer "it is mine" matters, and that one only the caller itself can
 * change. Before the scheduler starts there is no thread, and the owner of a taken mutex is NULL, too.
 * 호출 스레드 `me`가 버스를 잡고 있으면 1이다. 호출자 자신이 소유한 경우만 중요하며 그 결과는 자신만 바꿀 수 있다. 스케줄러
 * 시작 전에는 스레드가 없고 잠긴 mutex의 소유자도 NULL이다. */
static inline __attribute__((always_inline)) int spi_is_mine(const struct kw_device *bus, const kw_thread_t *me)
{
    const struct kw_spi_bus *b = bus->data;

    return b->lock.nest != 0u && b->lock.owner == me;
}

#if KW_DT_DMA_GRANTS > 0
/* For the door of class dma (dma/dma_owner.h).
 * dma 클래스 진입점용(dma/dma_owner.h) */
int kw_spi_is_mine(const struct kw_device *bus) { return spi_is_mine(bus, kw_thread_self()) && !kw_is_in_isr(); }
#endif

/* ---- the chip select of a flash -------------------------------------------------------------------
 * 플래시의 칩 선택선 */
/* The entry check: KW_EPERM for a line that belongs to a flash. A number above 7, which no controller has, counts as its low bits:
 * if they name a closed line, the call is refused here and not by the controller.
 * 진입 검사. 플래시 선이면 KW_EPERM이다. 어느 컨트롤러에도 없는 7보다 큰 번호는 하위 비트로 판단한다. 하위 비트가 차단된 선을
 * 가리키면 컨트롤러로 넘기기 전에 여기서 거부한다. */
static __attribute__((noinline)) int spi_entry(const struct kw_device *bus, const struct kw_spi_config *cfg)
{
    KW_DEVICE_REQUIRE(SPI, bus);
#if KW_DT_SPI_FLASH_CS > 0
    if (!KW_GUARD_CHECK(SPI_ENTRY, (kw_dt_spi_flash_cs(bus) >> (cfg->cs & 7u) & 1u) == 0u))
        return KW_EPERM;
#else
    (void)bus; (void)cfg;
#endif
    return KW_OK;
}

#if KW_DT_SPI_FLASH_CS > 0
#if KW_CFG_SIM_BUS
struct kw_spi_flash_cs kw_spi_test_flash;       /* spi_owner.h / spi_owner.h 참고 */
#define SPI_ROWS    (KW_DT_SPI_FLASH_CS + 1u)
#define SPI_ROW(i)  ((i) < KW_DT_SPI_FLASH_CS ? &kw_spi_flash_cs[i] : &kw_spi_test_flash)
#else
#define SPI_ROWS    KW_DT_SPI_FLASH_CS
#define SPI_ROW(i)  (&kw_spi_flash_cs[i])
#endif

/* For the drivers of flash chips: no export line, see spi_owner.h. As kw_spi_life(), for a device that has a row.
 * 플래시 칩 드라이버용. 내보내기 항목이 없다(spi_owner.h 참고). 표에 행이 있는 장치에 대한 kw_spi_life()와 같다. */
int kw_spi_flash_life(const struct kw_device *flash, uint32_t what)
{
    uint32_t i, state = kw_dev_state(flash);
    int mine = 0;

    for (i = 0u; i < SPI_ROWS; i++)
        mine |= SPI_ROW(i)->owner == flash;
    if (KW_GUARD_CHECK(SPI_LIFE, mine && (state == KW_DEV_STARTING || (what == KW_SPI_LIFE_STOP && state == KW_DEV_STOPPING))))
        return KW_OK;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)flash, what);
}

/* One pass for each row of kw_spi_flash_cs[], open for the time of one command. Open is one single value, which names the thread
 * and the row; every other one is closed, 0 and whatever a wild write leaves included. Written under the lock of the bus, by the
 * thread that it names; somebody who has jumped past the lock may read it meanwhile, a whole word like every other reader.
 * kw_spi_flash_cs[]의 행마다 명령 하나를 실행하는 동안만 유효한 허가 값을 둔다. 스레드와 행을 지정하는 값 하나만 열림을
 * 뜻한다. 0이나 엉뚱한 쓰기로 남은 값을 포함한 나머지는 모두 닫힘이다. 해당 스레드가 버스 락을 잡고 쓴다. 락을 우회한 쪽이
 * 그사이에 읽어도 다른 쪽과 마찬가지로 워드 전체를 읽는다. */
static uint32_t spi_pass[SPI_ROWS];

/* Bit 0 is set, because the address of a thread is even: never 0, also before the scheduler starts, where there is no thread.
 * 스레드 주소가 짝수라 비트 0을 켠다. 스레드가 없는 스케줄러 시작 전에도 값이 0이 되지 않는다. */
static inline uint32_t spi_pass_open(uint32_t row, const kw_thread_t *me)
{
    return (uint32_t)(uintptr_t)me ^ (0x4B570001u ^ row << 8);
}

/* A caller of the controller without the lock of a bus that has a flash. Nothing may be touched here, not even what the controller
 * remembers: the bus belongs to another thread. A free line is a mistake of the caller; the line of a flash is a trip, as in
 * kw_spi_pass().
 * 플래시가 있는 버스에서 락 없이 컨트롤러를 호출했다. 다른 스레드가 버스를 소유하므로 컨트롤러가 기억하는 값까지 아무것도
 * 건드리면 안 된다. 빈 선이면 호출자의 실수이고 플래시 선이면 kw_spi_pass()처럼 보호 장치가 발동한다. */
int kw_spi_not_held(const struct kw_device *bus, uint32_t flash_cs, uint32_t cs)
{
    if (KW_GUARD_CHECK(SPI_HELD, 0))
        return KW_OK;
    if ((flash_cs >> (cs & 7u) & 1u) == 0u)
        return KW_EPERM;
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, cs);
}

/* The issue check, for a line that is closed. It does not rely on anything that the entry has looked at. An interrupt handler has
 * no pass, also when it has interrupted the thread that has one.
 * 차단된 선에 대한 명령 실행 직전 검사. 진입할 때 검사한 결과에 의존하지 않는다. 인터럽트 핸들러에는 허가가 없다. 허가를 받은
 * 스레드를 중단하고 실행됐어도 같다. */
int kw_spi_pass(const struct kw_device *bus, uint32_t cs)
{
    const kw_thread_t *me = kw_thread_self();
    uint32_t i;
    int open = 0;

    kw_barrier();
    for (i = 0u; i < SPI_ROWS; i++)
        if (SPI_ROW(i)->bus == bus && SPI_ROW(i)->cs == cs)
            open |= spi_pass[i] == spi_pass_open(i, me) && !kw_is_in_isr();
    if (KW_GUARD_CHECK(SPI_ISSUE, open))
        return KW_OK;
    kw_spi_cfg_forget(bus->data);
    return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)bus, cs);
}
#endif

/* ---- transfers ------------------------------------------------------------------------------------
 * 전송 */
/* One jump to the operation of the controller. The lock of the bus is held, the arguments are checked.
 * 컨트롤러 연산으로 한 번 분기한다. 버스 락을 잡았고 인자를 확인한 상태다. */
static inline __attribute__((always_inline))
int spi_ctlr_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    return KW_API(bus, struct kw_spi_ops)->transfer(bus, cfg, bufs, n);
}

/* The arguments come before the state: a wrong call is refused without touching anything.
 * 잘못된 호출은 아무것도 건드리지 않고 거부하도록 상태보다 인자를 먼저 확인한다. */
static int spi_check(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    if (cfg == NULL || cfg->hz == 0u || bufs == NULL || n == 0u)
        return KW_EINVAL;
    while (n-- != 0u)
        if (bufs[n].len == 0u)
            return KW_EINVAL;
    return spi_entry(bus, cfg);
}

int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    int r = spi_check(bus, cfg, bufs, n);

    if (r == KW_OK)
        r = spi_lock_ready(bus);
    if (r == KW_OK) {
        r = spi_ctlr_transfer(bus, cfg, bufs, n);
        kw_spi_bus_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_transfer);

int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n)
{
    int r = spi_check(bus, cfg, bufs, n);

    if (r != KW_OK)
        return r;
    return spi_is_mine(bus, kw_thread_self()) ? spi_ctlr_transfer(bus, cfg, bufs, n) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_transfer_held);

/* ---- memory commands ------------------------------------------------------------------------------
 * 메모리 명령 */
/* The arguments alone. The driver of a flash comes in by kw_spi_mem_owner(), which has a check of its own for the line.
 * 인자만 확인한다. 플래시 드라이버는 선을 따로 검사하는 kw_spi_mem_owner()로 들어온다. */
static int spi_mem_is_bad(const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return cfg == NULL || cfg->hz == 0u || op == NULL || op->addr_len > 4u ||
           (op->addr_len == 3u && op->addr > 0xFFFFFFu) ||      /* the byte that is not sent makes it another address
                                                                 * 보내지 않은 바이트 때문에 다른 주소가 된다. */
           (op->len != 0u && op->data == NULL && (op->flags & KW_SPI_MEM_CHECK) == 0u);
}

static int spi_mem_check(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    return spi_mem_is_bad(cfg, op) ? KW_EINVAL : spi_entry(bus, cfg);
}

/* A memory command as a transfer: opcode, address and one FFh per 8 dummy clocks go into a header on the stack. Not inline: the
 * others would need that stack, too.
 * 메모리 명령을 일반 전송으로 처리한다. 스택의 헤더에 opcode, 주소, 더미 클록 8개당 FFh 하나를 넣는다. 인라인하면 다른
 * 경우에도 이만큼의 스택이 필요해 인라인하지 않는다. */
static __attribute__((noinline)) int spi_mem_as_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    struct kw_spi_buf bufs[2];
    uint32_t i, n = 1u + op->addr_len + op->dummy / 8u;
    uint8_t hdr[8];
    uint32_t addr;

    if ((op->flags & KW_SPI_MEM_LINES) != 0u || (op->dummy & 7u) != 0u || n > sizeof hdr)
        return KW_ENOTSUP;
    if ((op->flags & KW_SPI_MEM_CHECK) != 0u)
        return KW_OK;
    memset(hdr, 0xFF, sizeof hdr);
    hdr[0] = op->opcode;
    addr = op->addr;
    for (i = op->addr_len; i != 0u; --i) {
        hdr[i] = (uint8_t)addr;
        addr >>= 8;
    }
    bufs[0] = (struct kw_spi_buf){ hdr, NULL, n };
    bufs[1] = (struct kw_spi_buf){ NULL, NULL, op->len };
    if ((op->flags & KW_SPI_MEM_OUT) != 0u)
        bufs[1].tx = op->data;
    else
        bufs[1].rx = op->data;
    return spi_ctlr_transfer(bus, cfg, bufs, op->len != 0u ? 2u : 1u);
}

/* The lock is held, the arguments are checked.
 * 락을 잡았고 인자 검사를 마쳤다. */
static int spi_mem_run(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct kw_spi_ops *ops = KW_API(bus, struct kw_spi_ops);

    return ops->mem != NULL ? ops->mem(bus, cfg, op) : spi_mem_as_transfer(bus, cfg, op);
}

int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    int r = spi_mem_check(bus, cfg, op);

    if (r == KW_OK)
        r = spi_lock_ready(bus);
    if (r == KW_OK) {
        r = spi_mem_run(bus, cfg, op);
        kw_spi_bus_unlock(bus);
    }
    return r;
}
KW_EXPORT(spi, kw_spi_mem);

int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    int r = spi_mem_check(bus, cfg, op);

    if (r != KW_OK)
        return r;
    return spi_is_mine(bus, kw_thread_self()) ? spi_mem_run(bus, cfg, op) : KW_EPERM;
}
KW_EXPORT(spi, kw_spi_mem_held);

#if KW_DT_SPI_FLASH_CS > 0
/* For the drivers of flash chips: no export line, see spi_owner.h.
 * 플래시 칩 드라이버 전용. 내보내기 항목이 없다. spi_owner.h 참고 */
int kw_spi_mem_owner(const struct kw_device *owner, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op)
{
    const struct kw_spi_flash_cs *row = NULL;
    const kw_thread_t *me = kw_thread_self();
    uint32_t i, at = 0u;
    int r;

    for (i = 0u; i < SPI_ROWS; i++)
        if (owner != NULL && SPI_ROW(i)->owner == owner) {      /* NULL: the row of a disabled node, which nobody has
                                                                 * NULL이면 아무도 쓰지 않는 비활성 노드의 행이다. */
            row = SPI_ROW(i);
            at = i;
        }
    if (row == NULL)
        return KW_EPERM;
    if (spi_mem_is_bad(cfg, op))
        return KW_EINVAL;
    if (!spi_is_mine(row->bus, me))
        return KW_EPERM;
    if (!KW_GUARD_CHECK(SPI_OWNER, cfg->cs == row->cs))
        return kw_guard_trip(KW_GUARD_SITE_SPI_CS, (uint32_t)(uintptr_t)row->bus, cfg->cs);
    spi_pass[at] = spi_pass_open(at, me);
    kw_barrier();
    r = spi_mem_run(row->bus, cfg, op);
    kw_barrier();
    spi_pass[at] = 0u;
    return r;
}
#endif

/* ---- for loadable controller drivers --------------------------------------------------------------
 * 적재형 컨트롤러 드라이버용 */
#if KW_CFG_DRIVER_MODULES
/* A function of its own, so that its export key covers the table and the class part of the bus.
 * 내보내기 키에 연산 표와 버스의 클래스 부분을 포함하려고 별도 함수로 둔다. */
int kw_spi_driver_register(const struct kw_driver *drv, uint32_t compat)
{
    return kw_driver_register(drv, compat);
}
KW_EXPORT_HEADER(spi_drv, "kw/drivers/spi.h");
KW_EXPORT_RULE(spi_drv, "const " KW_EXPORT_CODES
               " KW_SPI_CPHA KW_SPI_CPOL KW_SPI_MODE_0 KW_SPI_MODE_3 KW_SPI_CS_HIGH KW_SPI_LSB_FIRST KW_SPI_MEM_ADDR_2 "
               "KW_SPI_MEM_ADDR_4 KW_SPI_MEM_DATA_2 KW_SPI_MEM_DATA_4 KW_SPI_MEM_LINES KW_SPI_MEM_OUT KW_SPI_MEM_CHECK");
KW_EXPORT_ATTR(spi_drv, kw_spi_driver_register, kw_spi_driver_register, "uses=kw_driver,kw_spi_ops,kw_spi_bus");
KW_EXPORT(spi_drv, kw_spi_bus_init);
KW_EXPORT(spi_drv, kw_spi_bus_lock);
KW_EXPORT(spi_drv, kw_spi_bus_unlock);
#endif
