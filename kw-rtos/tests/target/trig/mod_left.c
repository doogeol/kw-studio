/* A module that takes nothing back: a job in every frame, one that is far away, a standing list, and a trigger of its own to
 * which the firmware posts. The loader has to clean up.
 * 아무것도 회수하지 않는 모듈이다. 매 프레임 실행하는 작업, 먼 미래의 작업 하나, 상시 목록, 펌웨어가 작업을 등록하는 자체
 * 트리거를 남긴다. 로더가 정리해야 한다. */
#include <kw/kw_module.h>
#include <kw/kw_trig.h>
#include "trigmod.h"

static void note(const kw_trig_ctx_t *c, void *arg)
{
    trigmod_note((uint32_t)(uintptr_t)arg, c->frame, c->late);
}

static const kw_trig_ent_t e_left = { note, (void *)TRIGMOD_LEFT, 0, KW_TRIG_ISR, 0, 0 };
static const kw_trig_ent_t e_list[] = {
    { note, (void *)TRIGMOD_LIST, 0, KW_TRIG_ISR, 0, 0 }, { note, (void *)TRIGMOD_LIST, 0, KW_TRIG_SOFT, 0, 0 },
};
static const kw_trig_set_t list = { e_list, 1, 1, 0 };
static const kw_trig_cfg_t own_cfg = { .name = "own", .max_hard = 2, .max_soft = 2, .max_jobs = 4 };
static kw_trig_job_t j_each, j_far;
static kw_trig_t own;

static int left_init(void)
{
    kw_trig_t *vs = kw_trig_find("vsync");
    uint32_t got;
    int r;

    if (vs == NULL)
        return KW_ENOENT;
    kw_trig_job_init(&j_each, &e_left, 1, 0);
    kw_trig_job_init(&j_far, &e_left, 0, 0);
    r = kw_trig_attach(vs, &j_each, &got);
    if (r != KW_OK)
        return r;                                   /* the firmware does not allow it: KW_EPERM
                                                     * 펌웨어가 허용하지 않아 KW_EPERM을 반환한다 */
    trigmod_from(got);
    (void)kw_trig_post_in(vs, &j_far, 1000, NULL);
    (void)kw_trig_set_swap(vs, &list, NULL);
    return kw_trig_init(&own, &own_cfg);
}

static void left_exit(void) { }

KW_MODULE("left", 1, left_init, left_exit);
