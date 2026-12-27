/* Driver xspmi: an SPMI controller that sends one whole sequence per command. THE IP IS INVENTED, see xspmi.h.
 * xspmi는 명령마다 시퀀스 전체를 하나씩 보내는 SPMI 컨트롤러의 드라이버다. 가상의 IP로 xspmi.h를 참조한다. */
#include <stddef.h>
#include "spmi/xspmi.h"
#include <kw/drivers/clock.h>
#include <kw/dtcfg/xspmi.h>

#define XSPMI_TIMEOUT_US 20000u         /* a sequence has at most 19 frames: some microseconds on every bus speed
                                         * 시퀀스는 최대 19프레임이며 모든 버스 속도에서 몇 마이크로초면 된다. */

static uintptr_t xspmi_base(const struct kw_device *dev) { return ((const struct xspmi_cfg *)dev->cfg)->res.base; }

/* Interrupt handler; kw_drv_wait() calls it for polling, too. The lines go off only when suspend() has returned: an entry that
 * began before may stand in front of the lock until the block has no clock any more.
 * 인터럽트 핸들러다. kw_drv_wait()도 폴링할 때 호출한다. suspend()가 반환한 뒤에야 인터럽트 선이 꺼지므로 먼저 진입한 핸들러가
 * 블록의 클록이 꺼질 때까지 잠금을 기다릴 수 있다. */
static int xspmi_isr(const struct kw_device *dev)
{
    struct xspmi_data *d = dev->data;
    uint32_t key = kw_drv_spin_lock(&d->irq_lock);
    uint32_t st;
    int work;

    if (!d->on) {
        kw_drv_spin_unlock(&d->irq_lock, key);
        return 1;                                       /* not a line that nobody serves
                                                         * 처리할 핸들러가 없는 선으로 보지 않는다. */
    }
    st = kw_reg_read32(xspmi_base(dev) + XSPMI_STATUS);
    work = (st & XSPMI_ST_DONE) != 0u;
    if (work) {
        kw_reg_write32(xspmi_base(dev) + XSPMI_STATUS, XSPMI_ST_DONE);
        d->status = st;
        kw_drv_wake(&d->wait);
    }
    kw_drv_spin_unlock(&d->irq_lock, key);
    return work;
}

/* The register that holds byte i, for a block of data registers that begins at `first`.
 * `first`부터 시작하는 데이터 레지스터 블록에서 바이트 i가 들어 있는 레지스터 */
static uintptr_t word_at(const struct kw_device *dev, uint32_t first, uint32_t i) { return xspmi_base(dev) + first + (i & ~3u); }

/* Runs one sequence with the bus lock held. Bytes to send stand in WDATA already; d0: the first of them. st: STATUS of the
 * sequence. KW_OK: it has run; else it was stopped and the controller is idle.
 * 버스 잠금을 잡고 시퀀스 하나를 실행한다. 보낼 바이트는 이미 WDATA에 있고 d0은 그 첫 바이트다. st는 시퀀스의 STATUS다.
 * KW_OK면 실행을 마쳤고 그 외에는 중단되어 컨트롤러가 유휴 상태다. */
static int xspmi_run(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, uint32_t len, uint8_t d0,
                     uint32_t *st)
{
    struct xspmi_data *d = dev->data;
    uintptr_t base = xspmi_base(dev);
    uint32_t cmd = kw_spmi_wire_cmd(opcode, addr, len, d0) | KW_FIELD_PREP(XSPMI_CMD_SID, sid & 15u), key;
    int r;

    if (sid & KW_SPMI_SID_GROUP)
        cmd |= XSPMI_CMD_GROUP;
    kw_reg_write32(base + XSPMI_ADDR, addr);
    kw_drv_wait_prepare(&d->wait, dev);
    kw_reg_write32(base + XSPMI_CMD, cmd);
    r = kw_drv_wait(&d->wait, dev, xspmi_isr, XSPMI_TIMEOUT_US);
    if (r == KW_OK) {
        *st = d->status;
        return KW_OK;
    }
    key = kw_drv_spin_lock(&d->irq_lock);               /* the sequence may still run, or end now
                                                         * 시퀀스가 아직 실행 중이거나 지금 끝날 수 있다. */
    kw_reg_write32(base + XSPMI_CMD, XSPMI_CMD_ABORT);
    kw_reg_write32(base + XSPMI_STATUS, XSPMI_ST_DONE);
    kw_drv_spin_unlock(&d->irq_lock, key);
    return r;
}

/* What the ACK bit of a write or a command means.
 * 쓰기나 명령에서 ACK 비트가 뜻하는 것 */
static int xspmi_answer(uint8_t sid, uint32_t st)
{
    int ack = (st & XSPMI_ST_ACKBIT) != 0u;

    if (sid & KW_SPMI_SID_NOACK)
        return KW_OK;
    if (sid & KW_SPMI_SID_GROUP)
        ack = !ack;                                     /* only a member that saw an error drives the bit
                                                         * 오류를 감지한 장치만 이 비트를 구동한다. */
    return ack ? KW_OK : KW_EIO;
}

static int xspmi_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid)
{
    uint32_t st;
    int r = xspmi_run(dev, opcode, sid, 0u, 1u, 0u, &st);

    return r == KW_OK ? xspmi_answer(sid, st) : r;
}

static int xspmi_write_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, const uint8_t *buf,
                           uint32_t len)
{
    uint32_t i, word = 0, st;
    int r;

    for (i = 0; i < len; i++) {
        word |= (uint32_t)buf[i] << (8u * (i & 3u));
        if ((i & 3u) == 3u || i + 1u == len) {
            kw_reg_write32(word_at(dev, XSPMI_WDATA0, i), word);
            word = 0;
        }
    }
    r = xspmi_run(dev, opcode, sid, addr, len, buf[0], &st);
    return r == KW_OK ? xspmi_answer(sid, st) : r;
}

static int xspmi_read_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len)
{
    uint32_t i, word = 0, st;
    int r = xspmi_run(dev, opcode, sid, addr, len, 0u, &st);

    if (r != KW_OK)
        return r;
    if (st & XSPMI_ST_RDERR)
        return KW_EIO;
    for (i = 0; i < len; i++) {
        if ((i & 3u) == 0u)
            word = kw_reg_read32(word_at(dev, XSPMI_RDATA0, i));
        buf[i] = (uint8_t)(word >> (8u * (i & 3u)));
    }
    return KW_OK;
}

/* ---- life cycle -------------------------------------------------------------------------------------------
 * 수명 주기 */
/* Brings the hardware up and can be repeated: resume uses it, too.
 * 하드웨어를 가동한다. 반복할 수 있으며 resume에서도 쓴다. */
static int xspmi_hw_init(const struct kw_device *dev)
{
    const struct xspmi_cfg *cfg = dev->cfg;
    struct xspmi_data *d = dev->data;
    uintptr_t base = cfg->res.base;
    int r = kw_clk_enable(&cfg->res.clk);

    d->on = 0;
    if (r != KW_OK)
        return r;
    kw_reg_write32(base + XSPMI_CTRL, 0u);
    if (kw_reg_read32(base + XSPMI_CTRL) != 0u) {
        (void)kw_clk_disable(&cfg->res.clk);
        return KW_ENODEV;                               /* nothing answers at this address
                                                         * 이 주소에는 아무도 응답하지 않는다. */
    }
    kw_reg_write32(base + XSPMI_STATUS, XSPMI_ST_DONE);
    d->on = 1;
    kw_reg_write32(base + XSPMI_CTRL, XSPMI_CTRL_EN | XSPMI_CTRL_IE);
    return KW_OK;
}

static int xspmi_probe(const struct kw_device *dev)
{
    kw_spmi_bus_init(dev);
    return xspmi_hw_init(dev);
}

/* No SLEEP or SHUTDOWN goes to the slaves: what they do while the system sleeps is the board's decision.
 * 시스템이 잠든 동안 슬레이브가 할 일은 보드가 결정하므로 SLEEP이나 SHUTDOWN을 보내지 않는다. */
static int xspmi_suspend(const struct kw_device *dev)
{
    const struct xspmi_cfg *cfg = dev->cfg;
    struct xspmi_data *d = dev->data;
    uint32_t key;
    int r = kw_spmi_bus_lock(dev);                      /* waits for a call that is running / 진행 중인 호출을 기다린다. */

    if (r != KW_OK)
        return r;
    if (d->on) {                                        /* else off already, after a resume that failed
                                                         * 그 외에는 resume 실패 뒤 이미 꺼져 있다. */
        key = kw_drv_spin_lock(&d->irq_lock);
        kw_reg_write32(cfg->res.base + XSPMI_CTRL, 0u);
        kw_reg_write32(cfg->res.base + XSPMI_STATUS, XSPMI_ST_DONE);
        d->on = 0;                                      /* before the clock goes, under the lock of the handler
                                                         * 클록이 꺼지기 전에 핸들러의 잠금을 잡고 처리한다. */
        kw_drv_spin_unlock(&d->irq_lock, key);
        (void)kw_clk_disable(&cfg->res.clk);
    }
    kw_spmi_bus_unlock(dev);
    return KW_OK;
}

static void xspmi_remove(const struct kw_device *dev)
{
    (void)xspmi_suspend(dev);
}

const struct kw_spmi_ops xspmi_api = {                  /* not static: the generated device objects point to it
                                                         * 생성된 장치 객체가 가리키므로 static으로 두지 않는다. */
    .cmd = xspmi_cmd, .read_cmd = xspmi_read_cmd, .write_cmd = xspmi_write_cmd,
};

const struct kw_driver kw_drv_xspmi = {
    .isr = xspmi_isr, .probe = xspmi_probe, .remove = xspmi_remove, .suspend = xspmi_suspend, .resume = xspmi_hw_init,
    .api = &xspmi_api,
};

#ifdef KW_MODULE_BUILD
/* The firmware reserved the data of the device before it knew this driver.
 * 펌웨어는 이 드라이버를 알기 전에 장치 데이터 공간을 확보했다. */
_Static_assert(sizeof(struct xspmi_data) <= KW_DT_DATA_WORDS_XSPMI * sizeof(uintptr_t) &&
               _Alignof(struct xspmi_data) <= KW_DEV_DATA_ALIGN, "raise \"data-words\" in xspmi.json");
#endif
