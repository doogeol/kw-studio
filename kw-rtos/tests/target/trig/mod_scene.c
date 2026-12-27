/* A module that corrects the picture after a change of the scene: one value in the next frame, and a calculation in that frame and
 * the two after it. All of it starts in the same frame or not at all.
 * 장면이 바뀐 뒤 화면을 보정하는 모듈이다. 다음 프레임에서 값 하나를 적용하고 그 프레임과 이후 두 프레임에서 계산한다. 모두
 * 같은 프레임에 시작하거나 하나도 시작하지 않는다. */
#include <kw/kw_module.h>
#include <kw/kw_trig.h>
#include "trigmod.h"

static kw_trig_job_t j_lut, j_gain;

static void lut_isr(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    trigmod_note(TRIGMOD_LUT, c->frame, c->late);
}

static void gain_soft(const kw_trig_ctx_t *c, void *arg)
{
    (void)arg;
    if (c->late != 0u)
        return;
    trigmod_note(TRIGMOD_GAIN, c->frame, c->late);
}

static int on_scene_change(kw_trig_t *vs)
{
    static const kw_trig_ent_t e_lut = { lut_isr, NULL, 0, KW_TRIG_ISR, 0, 0 };
    static const kw_trig_ent_t e_gain = { gain_soft, NULL, 0, KW_TRIG_SOFT, 0, 0 };
    kw_trig_txn_t x;
    uint32_t got;
    int r;

    kw_trig_job_init(&j_lut, &e_lut, 0, 0);         /* once / 한 번 */
    kw_trig_job_init(&j_gain, &e_gain, 1, 3);       /* in every frame, three times / 매 프레임 한 번씩 세 번 */
    kw_trig_txn_begin(&x, vs);
    (void)kw_trig_txn_add(&x, &j_lut);
    (void)kw_trig_txn_add(&x, &j_gain);
    r = kw_trig_txn_commit(&x, kw_trig_frame(vs) + 1u, &got);
    if (r == KW_OK)
        trigmod_from(got);
    return r;
}

/* doc:begin exit */
static int scene_init(void)
{
    kw_trig_t *vs = kw_trig_find("vsync");

    return vs != NULL ? on_scene_change(vs) : KW_ENOENT;
}

static void scene_exit(void)
{
    (void)kw_trig_cancel(&j_lut, NULL);
    (void)kw_trig_cancel(&j_gain, NULL);
    (void)kw_trig_job_wait(&j_lut, KW_FOREVER);
    (void)kw_trig_job_wait(&j_gain, KW_FOREVER);
}

KW_MODULE("scene", 1, scene_init, scene_exit);
/* doc:end exit */
