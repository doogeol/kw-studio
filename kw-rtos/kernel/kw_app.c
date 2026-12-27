/* kw-rtos: the applications that are built into the firmware (kw/app.h).
 * kw-rtos 펌웨어에 내장한 애플리케이션이다(kw/app.h). */
#include <kw/app.h>

/* The records of all KW_APP() of the image, from the linker.
 * 링커가 제공하는 이미지 내 모든 KW_APP() 레코드다. */
#if defined(__APPLE__)
extern const struct kw_app apps_start[] __asm("section$start$__DATA$kw_apps");
extern const struct kw_app apps_end[] __asm("section$end$__DATA$kw_apps");
#elif KW_CFG_SIM_BUS                    /* no record, no section, no symbols: both addresses are 0 then
                                         * 레코드가 없으면 섹션도 심볼도 없어 두 주소 모두 0이다 */
extern const struct kw_app apps_start[] __asm("__start_kw_apps") __attribute__((weak));
extern const struct kw_app apps_end[] __asm("__stop_kw_apps") __attribute__((weak));
#else
extern const struct kw_app apps_start[] __asm("__kw_apps_start");
extern const struct kw_app apps_end[] __asm("__kw_apps_end");
#endif

void kw_app_exit(int code)
{
    const struct kw_app *a;
    const kw_thread_t *self = kw_thread_self();

    for (a = apps_start; a != apps_end; a++)
        if (a->thread == self)
            kw_atomic_set(a->result, (uint32_t)code ^ (uint32_t)KW_APP_RUNNING);
    kw_thread_exit();
    for (;;) { }
}

static void app_entry(void *arg)
{
    const struct kw_app *a = arg;
    char *argv[2];

    argv[0] = (char *)(uintptr_t)a->name;
    argv[1] = NULL;
    kw_app_exit(a->main(1, argv));
}

int kw_apps_start(void)
{
    const struct kw_app *a;
    int n = 0;

    for (a = apps_start; a != apps_end; a++, n++) {
        int r = kw_thread_create(a->thread, a->name, app_entry, (void *)(uintptr_t)a, a->stack, a->stack_size, a->prio,
                                 KW_AFFINITY_ANY);

        if (r != KW_OK)
            return r;
    }
    return n;
}

int32_t kw_app_result(const char *name)
{
    const struct kw_app *a;

    for (a = apps_start; a != apps_end; a++) {
        const char *p = a->name, *q = name;

        while (*p != '\0' && *p == *q) {
            p++;
            q++;
        }
        if (*p == *q)
            return (int32_t)(kw_atomic_get(a->result) ^ (uint32_t)KW_APP_RUNNING);
    }
    return KW_ENOENT;
}
