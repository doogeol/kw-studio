/* doc/drivers/model.md: one class, one driver, three devices.
 * doc/drivers/model.md의 예제다. 클래스 하나, 드라이버 하나, 장치 세 개를 쓴다. */
#include "doc_snip.h"
#include "../../drivers/doc/doclamp.h"
#include "devicetree_generated.h"
#include "kw_regfile.h"
#include "kw_sim_bus.h"

/* ---- the invented hardware: two of the three lamps exist ----
 * ---- 가상 하드웨어에서 램프 세 개 중 두 개만 있다. ---- */
static const struct kw_regdef defs[2] = {
    { .off = 0, .width = 4, .reset = 0x4C414D50u }, { .off = 4, .width = 4, .rw = 0xFFu },
};
static const struct kw_regdef nothing[2] = { { .off = 0, .width = 4, .reset = 0xFFFFFFFFu }, { .off = 4, .width = 4 } };
static struct kw_regfile lamps[3];
static uint32_t values[3][2];
static uint32_t rd(void *m, uint32_t off, uint32_t width) { return kw_regfile_read(m, off, width); }
static void wr(void *m, uint32_t off, uint32_t width, uint32_t v) { kw_regfile_write(m, off, width, v); }
static const struct kw_sim_model_ops ops = { rd, wr, NULL };
static struct kw_sim_region at[3] = {
    { KW_DT_LAMP0_REG_BASE, 8, &ops, &lamps[0], "lamp0" }, { KW_DT_LAMP1_REG_BASE, 8, &ops, &lamps[1], "lamp1" },
    { KW_DT_LAMP2_REG_BASE, 8, &ops, &lamps[2], "lamp2" },
};

static void hardware(void)
{
    for (int i = 0; i < 3; i++) {
        kw_regfile_init(&lamps[i], i < 2 ? defs : nothing, 2, values[i], &kw_sim_host_env, NULL);
        (void)kw_sim_bus_map(&at[i]);
    }
}

/* doc:begin use */
static void use(void)
{
    const struct kw_device *front = kw_dev_find("front-lamp");      /* by name: for a shell or a module
         * 셸이나 모듈에서 이름으로 찾는다. */

    doc_print("status lamp, level 10:  %d\n", kw_lamp_set(KW_DT_ALIAS_STATUS_LAMP, 10));    /* a constant of the image
         * 이미지에 고정된 상수 */
    doc_print("status lamp, level 100: %d\n", kw_lamp_set(KW_DT_ALIAS_STATUS_LAMP, 100));
    doc_print("front lamp, level 100:  %d\n", kw_lamp_set(front, 100));
    doc_print("read it back:           %d\n", kw_lamp_get(front, &(uint32_t){ 0 }));
    doc_print("lamp2, not fitted:      %d\n", kw_lamp_set(&kw_dev_lamp2, 1));
}
/* doc:end use */

void doc_main(void)
{
    hardware();
    /* doc:begin init */
    doc_print("devices that failed:    %d\n", kw_dev_init(1));      /* in the first thread: probe() of every device
         * 첫 스레드에서 각 장치의 probe()를 실행한다. */
    /* doc:end init */
    use();
    /* doc:begin pm */
    (void)kw_pm_suspend();
    doc_print("while suspended:        %d\n", kw_lamp_set(KW_DT_ALIAS_STATUS_LAMP, 1));
    (void)kw_pm_resume();
    doc_print("after the resume:       %d\n", kw_lamp_set(KW_DT_ALIAS_STATUS_LAMP, 1));
    /* doc:end pm */
    if (kw_sim_violations != 0u)
        doc_print("%s\n", kw_sim_last_violation());
}
