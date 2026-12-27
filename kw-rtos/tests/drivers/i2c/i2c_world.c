/* The simulated bus of the tests of class i2c, see i2c_world.h.
 * i2c 클래스 테스트의 시뮬레이션 버스다. i2c_world.h를 참조한다. */
#include "i2c_world.h"

struct xi2c_model hw;
struct i2c_regdev_model chip;
uint32_t clockless;

static void watch(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write)
{
    (void)arg; (void)width; (void)value; (void)is_write;
    if (addr - KW_DT_I2C0_REG_BASE < KW_DT_I2C0_REG_SIZE && simclk_on[BUS_CLOCK] <= 0)
        clockless++;
}

void world_power_on(void)
{
    static const struct kw_sim_region region = {
        KW_DT_I2C0_REG_BASE, KW_DT_I2C0_REG_SIZE, &xi2c_model_ops, &hw, "i2c0"
    };
    const struct kw_sim_model_cfg chip_cfg = { .param = { ADDR } };
    const struct kw_sim_model_cfg cfg = { .irq = { KW_DT_I2C0_IRQ }, .param = { 16000000 }, .link = { &chip } };
    uint32_t i;

    i2c_regdev_model_init(&chip, &kw_sim_host_env, &chip_cfg);
    for (i = 0; i < 0x20u; i++)
        chip.reg[0x10u + i] = (uint8_t)(0xA0u + i);
    xi2c_model_init(&hw, &kw_sim_host_env, &cfg);
    CHECK(kw_sim_bus_map(&region) == KW_OK);
    kw_sim_watch(watch, NULL);
    clockless = 0;
    memset(simclk_on, 0, sizeof simclk_on);
    simclk_fail = KW_OK;
}

void world_fresh(void)
{
    xi2c_model_hold_scl(&hw, 0);
    xi2c_model_hold_sda(&hw, 0);
    xi2c_model_bus_busy(&hw, 0);
    hw.arb_at = hw.hold_at = 0;
    chip.absent = 0;
    chip.nack_at = 0;
    chip.bus.stretch_us = 0;
    xi2c_model_log_clear(&hw);
}

/* ---- the other controller ---------------------------------------------------------------------------------
 * 상대 컨트롤러 */
void other_begin(enum xi2c_model_ext what, uint32_t arg) { xi2c_model_ext_begin(&hw, what, arg); }

int other_wait(void)
{
    uint32_t left = 10000;
    int r = -1;

    while (!xi2c_model_ext_done(&hw, &r) && left-- != 0u)
        world_step();
    return r;
}

static int other(enum xi2c_model_ext what, uint32_t arg)
{
    other_begin(what, arg);
    return other_wait();
}

int  other_start(uint32_t addr, int read) { return other(XI2C_EXT_START, addr << 1 | (read != 0)); }
int  other_write(uint32_t byte)           { return other(XI2C_EXT_WRITE, byte); }
int  other_read(int ack)                  { return other(XI2C_EXT_READ, ack != 0); }

void other_stop(void)
{
    uint32_t left = 10000;

    CHECK(other(XI2C_EXT_STOP, 0) == 0);
    while (kw_sim_irq_level(KW_DT_I2C0_IRQ) && left-- != 0u)
        world_step();                           /* the driver has taken the STOP, too / 드라이버가 STOP도 처리했다. */
}

/* ---- a target ------------------------------------------------------------------------------------------------
 * 타깃 */
#if KW_CFG_I2C_TARGET
static int recorder_event(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    struct recorder *r = arg;
    char text[8];
    int result = KW_I2C_T_ACK;

    switch (event) {
    case KW_I2C_TEV_START:
        strcpy(text, (x->flags & KW_I2C_TF_READ) ? "R" : "W");
        r->received = 0;
        if (r->refuse_start)
            result = KW_EBUSY;
        x->buf = &r->in;
        break;
    case KW_I2C_TEV_RX:
        snprintf(text, sizeof text, "w%02X", x->buf[0]);
        result = ++r->received == r->refuse_at ? KW_EIO : KW_I2C_T_ACK;
        break;
    case KW_I2C_TEV_TX:
        strcpy(text, "r");
        break;
    default:
        strcpy(text, x->status == KW_I2C_END_STOP ? "P" : x->status == KW_I2C_END_RESTART ? "S" : x->status == KW_EIO ? "E" : "T");
        r->count = x->count;
        break;
    }
    if (event == KW_I2C_TEV_TX || (event == KW_I2C_TEV_START && (x->flags & KW_I2C_TF_READ))) {
        r->out = r->reply++;
        x->buf = &r->out;
        x->len = 1;
    }
    if (!kw_is_in_isr())
        strcpy(text, "!");
    if (strlen(r->log) + strlen(text) < sizeof r->log)
        strcat(r->log, text);
    return result;
}

void recorder_init(struct recorder *r, uint32_t addr)
{
    memset(r, 0, sizeof *r);
    r->tgt = (struct kw_i2c_target){ .fn = recorder_event, .arg = r, .addr = (uint16_t)addr };
}
#endif

/* ---- i2c1: a controller that has nothing but the mandatory operations -------------------------------------------
 * i2c1은 필수 연산만 있는 컨트롤러다. */
#if KW_CFG_DRIVER_MODULES
struct i2cbasic_data { struct kw_i2c_bus bus; };
_Static_assert(sizeof(struct i2cbasic_data) <= KW_DT_DATA_WORDS_I2CBASIC * sizeof(uintptr_t), "raise data-words in i2cbasic.json");
uint32_t i2cbasic_xfers;

static int basic_xfer(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num)
{
    (void)dev; (void)addr; (void)msgs; (void)num;
    i2cbasic_xfers++;
    return KW_OK;
}
static int basic_set_speed(const struct kw_device *dev, uint32_t hz) { (void)dev; return hz < 1000u ? KW_EINVAL : KW_OK; }
static int basic_probe(const struct kw_device *dev) { return kw_i2c_bus_init(dev, 100000, 0, 8, 2); }
static int basic_suspend(const struct kw_device *dev)
{
    int r = kw_i2c_bus_lock(dev);

    if (r == KW_OK)
        kw_i2c_bus_unlock(dev);
    return r;
}
static void basic_remove(const struct kw_device *dev) { (void)basic_suspend(dev); }

const struct kw_i2c_ops i2cbasic_api = { .xfer = basic_xfer, .set_speed = basic_set_speed };
const struct kw_driver i2cbasic_drv = {
    .probe = basic_probe, .remove = basic_remove, .suspend = basic_suspend, .api = &i2cbasic_api,
};
#endif
